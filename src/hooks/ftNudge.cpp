#include "editPayload.h"
#include "files.h"
#include "hook.h"
#include "hookMemory.h"
#include "pastedJson.h"
#include "process.h"
#include "toolMentions.h"
#include "wallClock.h"

#include <algorithm>
#include <optional>

namespace {
	constexpr double WINDOW_SECONDS = 180;
	constexpr std::size_t MOST_CALLS = 30;
	const std::string TOOL_PREFIX = "mcp__ftmcp__";

	const std::string SKIP_REREAD = "You read this file with ft_show and are now editing it. When you already have the "
		"exact text — a spec block, a line you just saw, an ft_grep [unique] hit — go straight to ft_batch: ft verifies "
		"the anchor itself, so re-reading a file to confirm before editing it is a wasted round-trip.";
	const std::string ONE_BATCH = "That is a second edit call in quick succession. Prefer ONE ft_batch for the whole "
		"change — every file and every op in a single call. It is cheaper, and each file is written whole or not at all.";
	const std::string READ_TOGETHER = "You are reading files one at a time. Read them together in one call — "
		"ft_show(files=[\"a\",\"b\", ...]) returns every file in a single result — instead of a separate ft_show or "
		"ft_grep per file.";

	struct recentCall {
		bool isEdit = false;
		// An edit that ft_batch made, which could have been part of another. A new file is only made by ft_write.
		bool isBatch = false;
		bool isShow = false;
		// A read of one file, which could have been one of several in a call.
		bool readsOne = false;
		Strings files;
		double time = 0;
	};

	// The paths in a text or a list of them, which may come as JSON text.
	Strings pathsIn(const hookCall& call, const Json& given) {
		const Json value = pastedJson::orDecoded(given);
		if(value.isText() && !value.textView().empty()) return {call.placed(value.text())};
		Strings paths;
		for(const std::string& path : value.texts()) {
			if(!path.empty()) paths.push_back(call.placed(path));
		}
		return paths;
	}

	recentCall showCall(const hookCall& call) {
		const Json& input = call.input();
		const Json reads = pastedJson::orDecoded(input["reads"]);
		const Json several = pastedJson::orDecoded(input["files"]);
		if(several.isList()) return {.isShow = true, .files = pathsIn(call, several)};
		if(!reads.isList()) return {.isShow = true, .readsOne = true, .files = pathsIn(call, input["file"])};
		recentCall shown;
		shown.isShow = true;
		for(const Json& read : reads.items()) {
			for(const std::string& file : pathsIn(call, read["file"])) shown.files.push_back(file);
		}
		return shown;
	}

	// A search of a folder or a glob goes over many files in its one call.
	recentCall grepCall(const hookCall& call) {
		const Strings paths = pathsIn(call, call.input()["files"]);
		const bool readsOne = paths.size() == 1 && !call.input()["recursive"].truthy() && !files::isFolder(paths[0])
			&& paths[0].find_first_of("*?[") == text::npos;
		return {.readsOne = readsOne, .files = paths};
	}

	// Nothing for a tool there is no advice on, and for an edit that changed nothing.
	std::optional<recentCall> describedCall(const hookCall& call) {
		if(call.isEdit() && call.wroteNothing()) return std::nullopt;
		if(call.isEdit()) {
			return recentCall{.isEdit = true, .isBatch = call.tool() == TOOL_PREFIX + "ft_batch",
				.files = editPayload(call).files().keys()};
		}
		if(call.tool() == TOOL_PREFIX + "ft_show") return showCall(call);
		if(call.tool() == TOOL_PREFIX + "ft_grep") return grepCall(call);
		return std::nullopt;
	}

	Json stored(const recentCall& call) {
		return Json::object({{"edit", call.isEdit}, {"batch", call.isBatch}, {"show", call.isShow},
			{"one", call.readsOne}, {"files", call.files}, {"t", call.time}});
	}

	// The calls of the last minutes.
	std::vector<recentCall> callsIn(const Json& state, double now) {
		std::vector<recentCall> calls;
		for(const Json& kept : state["calls"].items()) {
			const recentCall call{.isEdit = kept["edit"].truthy(), .isBatch = kept["batch"].truthy(),
				.isShow = kept["show"].truthy(), .readsOne = kept["one"].truthy(), .files = kept["files"].texts(),
				.time = kept["t"].real()};
			if(now - call.time <= WINDOW_SECONDS) calls.push_back(call);
		}
		return calls;
	}

	bool sharesFile(const recentCall& first, const recentCall& second) {
		return std::ranges::any_of(first.files, [&](const std::string& file) { return text::isOneOf(file, second.files); });
	}

	bool readsAnother(const recentCall& earlier, const recentCall& call) {
		return earlier.readsOne
			&& std::ranges::any_of(earlier.files, [&](const std::string& file) { return !text::isOneOf(file, call.files); });
	}

	struct advice {
		std::string key;
		std::string text;
	};

	// What there is to say of a call after these, the most specific first.
	std::vector<advice> adviceOn(const recentCall& call, const std::vector<recentCall>& earlier) {
		std::vector<advice> found;
		const auto wasShown = [&](const recentCall& each) { return each.isShow && sharesFile(each, call); };
		const auto wasBatch = [](const recentCall& each) { return each.isBatch; };
		const auto wasOther = [&](const recentCall& each) { return readsAnother(each, call); };
		if(call.isEdit && std::ranges::any_of(earlier, wasShown)) found.push_back({"skip_reread", SKIP_REREAD});
		if(call.isBatch && std::ranges::any_of(earlier, wasBatch)) found.push_back({"one_batch", ONE_BATCH});
		if(call.readsOne && std::ranges::any_of(earlier, wasOther)) found.push_back({"read_together", READ_TOGETHER});
		return found;
	}

	class ftNudge : public hook {
	public:
		std::string name() const override { return "ftNudge"; }
		std::string purpose() const override { return "tells the model once how to do the same with fewer calls of ft"; }
		hookPlace place() const override {
			return {.event = "PostToolUse", .matcher = "mcp__ftmcp__ft_show|mcp__ftmcp__ft_grep|"
				+ std::string(hookPlace::FT_EDITS)};
		}

		void answer(const hookCall& call) const override {
			const std::string session = call.session();
			std::optional<recentCall> current = describedCall(call);
			if(session.empty() || !current) return;
			std::string said;
			const bool isKept = hookMemory::temporary("ftmcp-nudge", session).change([&](Json& state) {
				current->time = wallClock::preciseNow();
				std::vector<recentCall> calls = callsIn(state, current->time);
				said = newAdvice(state, adviceOn(*current, calls));
				calls.push_back(*current);
				remember(state, calls);
			});
			if(!said.empty()) hookCall::addContext(said);
			if(!isKept) console::err(name() + ": the call cannot be noted: " + files::lastProblem() + "\n");
		}

	private:
		// The first advice that names no tool that is off and was not given yet, which is noted; '' for none.
		static std::string newAdvice(Json& state, const std::vector<advice>& found) {
			for(const advice& each : found) {
				if(text::isOneOf(each.key, state["fired"].texts())) continue;
				const std::string said = toolMentions::advice(each.text);
				if(said.empty()) continue;
				state["fired"].push(each.key);
				return said;
			}
			return "";
		}

		static void remember(Json& state, const std::vector<recentCall>& calls) {
			Json kept = Json::list();
			const std::size_t skipped = calls.size() - std::min(calls.size(), MOST_CALLS);
			const std::size_t count = calls.size();
			for(std::size_t index = skipped; index < count; index++) kept.push(stored(calls[index]));
			state["calls"] = kept;
		}
	};
}

std::unique_ptr<hook> hookKinds::ftNudge() {
	return std::make_unique<class ftNudge>();
}
