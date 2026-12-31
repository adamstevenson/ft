#include "callAdvisor.h"
#include "fail.h"
#include "files.h"
#include "givenPath.h"
#include "givenValue.h"
#include "pipeTool.h"
#include "toolMentions.h"
#include "toolStep.h"

namespace {
	// The call that makes a run worth a note: two alike may be a retry, three are a loop.
	constexpr std::size_t RUN_LENGTH = 3;
	// The tools that already loop or run in the background.
	const Strings LOOPS = {"each", "retry", "job"};
	// What ft_show applies to each of its files as to the one of file.
	const Strings PARTS_OF_EACH = {"start", "end", "last", "bytes", "around", "from", "to", "hex", "clip", "map"};

	// Whether ft_each can take calls of the tool together.
	bool isLoopable(const std::string& tool) {
		const std::string name = mcpTool::stepName(tool);
		return !text::isOneOf(name, pipeTool::NOT_STEPS) && !text::isOneOf(name, LOOPS);
	}

	// Where two calls' arguments differ: a parameter, or one item of a list or object it holds.
	struct place {
		std::string parameter;
		// The item's key, or its number in a list; '' for the parameter's own value.
		std::string item;

		bool operator==(const place&) const = default;
		bool isNone() const { return parameter.empty(); }
		// "file" or "args[1]"
		std::string words() const {
			if(item.empty()) return parameter;
			return parameter + "[" + item + "]";
		}

		// The value there, in a call's arguments.
		Json& in(Json& arguments) const {
			Json& value = arguments[parameter];
			if(item.empty()) return value;
			if(value.isList()) return value.items()[static_cast<std::size_t>(text::toInteger(item))];
			return value[item];
		}
	};

	bool isSingle(const Json& value) {
		return !value.isNull() && !givenValue::isGroup(value);
	}

	// The key of the one single value that differs between two lists or objects of one size, '' when none or several do.
	std::string differingItem(const Json& before, const Json& after) {
		if(!givenValue::isGroup(before) || !givenValue::isGroup(after) || before.size() != after.size()) return "";
		if(before.isList() != after.isList()) return "";
		const Json::List earlier = givenValue::list(before);
		const Json::List later = givenValue::list(after);
		const Strings keys = givenValue::keys(after);
		if(keys != givenValue::keys(before)) return "";
		std::string found;
		for(std::size_t index = 0; index < later.size(); index++) {
			if(earlier[index] == later[index]) continue;
			if(!found.empty() || !isSingle(later[index])) return "";
			found = std::to_string(index);
			if(!keys.empty()) found = keys[index];
		}
		return found;
	}

	// The one single value in which two calls' arguments differ; none for calls that differ in no place or in several.
	place differingPlace(const Json& before, const Json& after) {
		if(givenValue::keys(before) != givenValue::keys(after)) return {};
		place found;
		for(const auto& [name, value] : after.fields()) {
			const Json& earlier = before[name];
			if(earlier == value) continue;
			if(!found.isNone()) return {};
			found = {name, ""};
			if(isSingle(earlier) && isSingle(value)) continue;
			found.item = differingItem(earlier, value);
			if(found.item.empty()) return {};
		}
		return found;
	}

	std::string baseArgument(const std::string& base) {
		if(base.empty()) return "";
		return " base=" + Json(base).plain();
	}

	// " start=1 end=40", the arguments but the one named.
	std::string argumentsBeside(const std::string& parameter, const Json& arguments) {
		std::string words;
		for(const auto& [name, value] : arguments.fields()) {
			if(name != parameter) words += " " + name + "=" + value.plain();
		}
		return words;
	}

	bool allNameFiles(const Json::List& values, const std::string& base) {
		for(const Json& value : values) {
			if(!value.isText()) return false;
			if(!files::isFile(givenPath::under(base, value.text()))) return false;
		}
		return true;
	}

	// files=["dir/*.ext"] when every value is a file in one folder with one extension, files=[...] when every
	// value is a file, else items=[...].
	std::string itemsArgument(const Json::List& values, const std::string& base) {
		if(!allNameFiles(values, base)) return "items=" + Json(values).plain();
		Strings globs;
		for(const Json& value : values) {
			const std::string path = value.text();
			std::string glob = files::folderOf(path) + "/*." + files::extensionOf(path);
			if(files::folderOf(path) == ".") glob.erase(0, 2);
			globs.push_back(glob);
		}
		globs = givenValue::distinct(globs);
		if(globs.size() == 1 && !text::endsWith(globs[0], ".")) return "files=" + Json(globs).plain();
		return "files=" + Json(values).plain();
	}

	// Calls of one tool in a row that differ in a single argument are a shell loop written out by hand: each costs
	// a turn, where one call does them all. The third such call's reply ends with that call, once a run, as a model that
	// goes on has read it: the tool's own list form when it has one (file varies, files takes them all), else the ft_each
	// call with {item} standing where the varying value went. ft_each shows only the first line of each answer, so reads
	// and searches of one file each are sent to the list with their other arguments kept.
	class repeatedCalls : public callAdvisor {
	public:
		explicit repeatedCalls(const toolTable& tools) : tools(tools) {}

		Strings notesFor(const std::string& tool, const Json& arguments) override {
			const alikeCalls longer = extended(tool, arguments);
			if(longer.values.size() != RUN_LENGTH) return {};
			const std::string differ = std::to_string(RUN_LENGTH) + " " + tool + " calls in a row differ only in "
				+ longer.differs.words() + "; ONE ";
			Json call = arguments;
			std::string base;
			// The base every call shares goes beside the step; one that varies is what {item} stands for.
			if(longer.differs.parameter != "base") {
				base = arguments["base"].text();
				call.fields().erase("base");
			}
			const std::string list = listParameter(longer);
			if(!list.empty()) {
				return {differ + tool + " call takes them all, and the rest: " + list + "=" + Json(longer.values).plain()
					+ argumentsBeside(longer.differs.parameter, call) + baseArgument(base)};
			}
			if(toolMentions::isHidden("each")) return {};
			longer.differs.in(call) = "{item}";
			const Json step = Json::object({{"tool", mcpTool::stepName(tool)}}).with(call);
			if(isRefused(step)) return {};
			return {differ + "call runs them all, and the rest: ft_each step=" + step.plain() + " "
				+ itemsArgument(longer.values, base) + baseArgument(base)};
		}

		void remember(const std::string& tool, const Json& arguments) override {
			run = extended(tool, arguments);
		}

	private:
		// Calls in a row: their tool, the last one's arguments, where they differ (none until a second call names it) and the
		// values there, in order.
		struct alikeCalls {
			std::string tool;
			Json arguments;
			place differs;
			Json::List values;
		};

		toolTable tools;
		alikeCalls run;

		// Whether ft_each would not take the step, as one that writes with git.
		bool isRefused(const Json& step) const {
			return failureOf([&]() { toolStep(tools).checked("step", step); }).has_value();
		}

		// The run with this call added: longer when the call is the same tool and differs from the last in the same one
		// place, else a new run that starts with it.
		alikeCalls extended(const std::string& tool, const Json& arguments) const {
			if(!isLoopable(tool)) return {};
			const alikeCalls fresh = {tool, arguments, {}, {}};
			if(tool != run.tool) return fresh;
			const place differs = differingPlace(run.arguments, arguments);
			if(differs.isNone()) return fresh;
			Json before = run.arguments;
			Json after = arguments;
			Json::List values = run.values;
			if(differs != run.differs) values = {differs.in(before)};
			// The note is given once, so a run past it is remembered as longer, not by its values.
			if(values.size() <= RUN_LENGTH) values.push_back(differs.in(after));
			return {tool, arguments, differs, values};
		}

		// Whether the list form of the call's tool takes this argument too.
		static bool isKeptByList(const alikeCalls& calls, const std::string& name) {
			if(name == calls.differs.parameter || name == "base") return true;
			return calls.tool == "ft_show" && calls.differs.parameter == "file" && text::isOneOf(name, PARTS_OF_EACH);
		}

		// The list parameter that takes every value of the varying one (files for file, urls for url), or ''. Only for a call
		// whose other arguments that list form is known to take.
		std::string listParameter(const alikeCalls& calls) const {
			const bool isOnlyFile = calls.differs.parameter == "files"
				&& givenValue::list(calls.arguments["files"]).size() == 1;
			if(calls.tool == "ft_grep" && isOnlyFile) return "files";
			if(!calls.differs.item.empty()) return "";
			for(const std::string& name : givenValue::keys(calls.arguments)) {
				if(!isKeptByList(calls, name)) return "";
			}
			const std::string plural = calls.differs.parameter + "s";
			for(const std::shared_ptr<const mcpTool>& tool : tools) {
				if(tool->name == calls.tool && tool->parameters()[plural]["type"] == Json("array")) return plural;
			}
			return "";
		}
	};
}

callAdvisors::Made callAdvisors::repeatedCalls(const toolTable& tools) {
	return std::make_unique<::repeatedCalls>(tools);
}
