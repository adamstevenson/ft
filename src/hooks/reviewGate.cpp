#include "codeFile.h"
#include "commitDiff.h"
#include "files.h"
#include "hash.h"
#include "hook.h"
#include "hookMemory.h"
#include "pastedJson.h"
#include "process.h"
#include "regex.h"
#include "skipLog.h"

#include <algorithm>

namespace {
	constexpr std::size_t REMEMBERED_PASSES = 20;
	const std::string OVERRIDE = "REVIEW_GATE";
	const std::string NO_TEXT = "not reviewed, as git shows only that it differs";
	const std::string GENERATED = "generated: only lines longer than anybody writes, nothing to review";
	// With the sign that stands before it.
	constexpr std::size_t LONGEST_DIFF_LINE = codeFile::LONGEST_LINE + 1;

	// The lines a diff adds and removes, with their signs. Before the first @@ such a line names a file.
	Strings changedLines(const std::string& diff) {
		Strings changed;
		bool isInHeading = true;
		for(const std::string& line : text::split("\n", diff)) {
			if(text::startsWith(line, "@@")) isInHeading = false;
			if(isInHeading) continue;
			if(text::startsWith(line, "+") || text::startsWith(line, "-")) changed.push_back(line);
		}
		return changed;
	}

	// Build output is told by its shape, since a minified file is a few endless lines whatever it is called.
	bool isGenerated(const std::string& diff) {
		const Strings changed = changedLines(diff);
		return !changed.empty() && std::ranges::all_of(changed,
			[](const std::string& line) { return line.size() > LONGEST_DIFF_LINE; });
	}

	std::string withClippedLines(const std::string& diff) {
		Strings lines = text::split("\n", diff);
		for(std::string& line : lines) line = codeReview::clippedLine(line, LONGEST_DIFF_LINE);
		return text::join("\n", lines);
	}

	// What git answers for a file without a text to show, as one that .gitattributes marks -diff. The lines of a text all
	// begin with a sign.
	bool isWithoutText(const std::string& diff) {
		return regex::matches("~^Binary files .* differ$~m", diff);
	}

	// The diffs this session's reviews have passed. An edit after a pass makes another diff, which is reviewed anew.
	class passedDiffs {
	public:
		explicit passedDiffs(const std::string& session)
			: session(session), memory(hookMemory::temporary("review-gate", session)) {}

		bool has(const std::string& hash) const {
			return !session.empty() && text::isOneOf(hash, memory.load()["passed"].texts());
		}

		void add(const std::string& hash) const {
			if(session.empty()) return;
			const bool isKept = memory.change([&](Json& state) {
				Strings passed = state["passed"].texts();
				passed.push_back(hash);
				if(passed.size() > REMEMBERED_PASSES) passed.erase(passed.begin());
				state["passed"] = passed;
			});
			if(isKept) return;
			console::err("reviewGate: this pass cannot be noted, so the commit is reviewed again next time: "
				+ files::lastProblem() + "\n");
		}

	private:
		std::string session;
		hookMemory memory;
	};

	// Holds a commit of code for a review the session did not grade itself. Input it cannot read lets the call through, a
	// diff it cannot read holds it, and a review that could not run is logged and let through: a gate that holds on its
	// own timeouts gets switched off.
	class reviewGate : public hook {
	public:
		std::string name() const override { return "reviewGate"; }
		std::string purpose() const override { return "holds a commit of code by ft_git until a model's review passes"; }
		hookPlace place() const override {
			return {.event = "PreToolUse", .matcher = "mcp__ftmcp__ft_git", .seconds = codeReview::HOOK_SECONDS};
		}

		void answer(const hookCall& call) const override {
			if(call.tool() != "mcp__ftmcp__ft_git") return;
			const Strings arguments = argumentsOf(call);
			if(arguments.empty() || arguments[0] != "commit") return;
			const std::string folder = folderOf(call);
			const commitScope scope = commitScope::of(arguments);
			const commitDiff change(folder, scope);
			if(!change.mayHoldCode()) return;
			if(process::environmentValue(OVERRIDE) == "off") {
				logSkip(OVERRIDE + "=off", folder, scope.paths);
				return;
			}
			const std::optional<std::vector<codeReview::chunk>> chunks = change.chunks();
			if(!chunks) {
				hookCall::deny("review-gate: could not read the diff for " + text::join(", ", scope.paths) + " in " + folder
					+ ". The gate will not pass what it cannot see, so the commit is held. Check the repo path, or set " + OVERRIDE
					+ "=off to override (the override is logged).");
				return;
			}
			if(!chunks->empty()) judge(*chunks, folder, passedDiffs(call.session()));
		}

	private:
		// As ft_git reads them: a list, also as JSON text, whose numbers are words too.
		static Strings argumentsOf(const hookCall& call) {
			Json given = pastedJson::orDecoded(call.input()["args"]);
			if(given.isObject()) given = given.fields().values();
			Strings arguments;
			for(const Json& word : given.items()) arguments.push_back(word.text());
			return arguments;
		}

		// The base when there is no dir, as for ft_git.
		static std::string folderOf(const hookCall& call) {
			for(const char* name : {"dir", "base"}) {
				const std::string given(call.input()[name].textView());
				if(!given.empty()) return call.placed(given);
			}
			return files::currentFolder();
		}

		static std::string hashOf(const std::vector<codeReview::chunk>& chunks) {
			std::string change;
			for(const auto& [label, body] : chunks) change += label + "\n" + body;
			return hash::ofText(change, "md5");
		}

		static void judge(const std::vector<codeReview::chunk>& chunks, const std::string& folder,
			const passedDiffs& passed) {
			const std::string hash = hashOf(chunks);
			if(passed.has(hash)) return;
			const codeReview::outcome result = codeReview::of(written(chunks, folder));
			if(result.isBlocked) {
				hookCall::deny("review-gate: the review found problems worth answering before this is committed.\n\n"
					+ result.findings + "\n\nFix them and commit again, or set " + OVERRIDE
					+ "=off if you disagree (the override is logged).");
			} else if(!result.unreviewed.empty()) {
				logSkip("unreviewed: " + text::join(" ", result.unreviewed), folder, {});
			} else {
				passed.add(hash);
			}
		}

		// The chunks somebody wrote and the reviewer can read. The others are named, as nobody has read them.
		static std::vector<codeReview::chunk> written(const std::vector<codeReview::chunk>& chunks,
			const std::string& folder) {
			std::vector<codeReview::chunk> kept;
			Strings generated;
			Strings withoutText;
			for(const codeReview::chunk& chunk : chunks) {
				if(isGenerated(chunk.body)) {
					generated.push_back(chunk.label);
				} else if(isWithoutText(chunk.body)) {
					withoutText.push_back(chunk.label);
				} else {
					kept.push_back({chunk.label, withClippedLines(chunk.body)});
				}
			}
			tellUnread(GENERATED, folder, generated);
			tellUnread(NO_TEXT, folder, withoutText);
			return kept;
		}

		static void tellUnread(const std::string& reason, const std::string& folder, const Strings& paths) {
			if(paths.empty()) return;
			logSkip(reason, folder, paths);
			console::err("reviewGate: " + reason + ": " + text::join(", ", paths) + "\n");
		}

		static void logSkip(const std::string& reason, const std::string& folder, const Strings& paths) {
			skipLog("review-gate-skips.log").add(reason, folder + "  " + text::join(" ", paths));
		}
	};
}

std::unique_ptr<hook> hookKinds::reviewGate() {
	return std::make_unique<class reviewGate>();
}
