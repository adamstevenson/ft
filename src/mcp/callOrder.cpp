#include "callOrder.h"

#include "batchTool.h"
#include "callAdvisor.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftCall.h"
#include "gitRun.h"
#include "givenPath.h"
#include "givenValue.h"
#include "pastedJson.h"
#include "toolParameters.h"

#include <algorithm>
#include <filesystem>

namespace {
	// Tools by their names less the ft_.
	const Strings WRITERS = {"batch", "write", "replace", "rm", "mv", "cp", "mkdir", "chmod"};
	const Strings PROGRAM_RUNNERS = {"exec", "run", "test", "rs", "git"};
	const Strings STEP_RUNNERS = {"pipe", "each", "retry"};
	const Strings WRITING_GIT = {"add", "restore", "commit"};
	// The parameters that name paths in every tool that has them.
	const Strings PATHS = {"file", "files", "paths", "archive", "against", "dir", "save"};
	// Text that is no path, and may be long.
	const Strings PAYLOADS = {"content", "stdin", "text", "code"};
	// The root, for paths that only a snapshot knows or a symlink that is still to be made.
	const std::string EVERYTHING = "/";

	bool isArchiveWriter(const std::string& action) {
		return action == "create" || action == "extract";
	}

	bool isWritingGit(const Json& arguments) {
		const Strings words = gitReads::words(arguments);
		return !words.empty() && text::isOneOf(words[0], WRITING_GIT);
	}

	bool writes(const std::string& tool, const Json& arguments) {
		const std::string action = arguments["action"].text();
		if(tool == "archive") return isArchiveWriter(action);
		if(tool == "snapshot") return text::isOneOf(action, {"save", "restore", "drop"});
		if(tool == "link") return !arguments["target"].isNull();
		if(tool == "encoding") return arguments["to_utf8"].truthy() || arguments["to_lf"].truthy();
		if(tool == "decode") return !arguments["to"].isNull();
		if(tool == "http") return !arguments["save"].isNull();
		if(tool == "git") return isWritingGit(arguments);
		return text::isOneOf(tool, WRITERS);
	}

	// Of a call that writes: whether it may put a symlink where it writes.
	bool makesLinks(const std::string& tool) {
		return text::isOneOf(tool, {"link", "mv", "cp", "archive", "snapshot", "git"});
	}

	bool runsProgram(const std::string& tool, const Json& arguments) {
		if(tool == "job") return arguments["action"] == Json("start");
		return text::isOneOf(tool, PROGRAM_RUNNERS);
	}

	// The values of these parameters, each of a list by itself, a text that lists several paths taken apart.
	Json::List valuesOf(const Json& arguments, const Strings& names) {
		Json::List values;
		for(const std::string& name : names) {
			const Json given = pastedJson::orDecoded(arguments[name]);
			if(given.isNull()) continue;
			for(const Json& value : givenValue::list(ftCall::separated(given, arguments["base"]))) values.push_back(value);
		}
		return values;
	}

	// The ends of what ft_mv or ft_cp transfers, from or to, one alone or in pairs.
	Json::List endsOf(const Json& arguments, const Strings& ends) {
		Json::List values = valuesOf(arguments, ends);
		for(const Json& pair : givenValue::list(pastedJson::orDecoded(arguments["moves"]))) {
			for(const std::string& end : ends) values.push_back(pair[end]);
		}
		return values;
	}

	Json::List namedBy(const std::string& tool, const Json& arguments) {
		if(tool == "batch") {
			Json::List files;
			for(const Json& edit : batchTool::editsIn(arguments)) files.push_back(edit["file"]);
			return files;
		}
		if(tool == "mv" || tool == "cp") return endsOf(arguments, {"from", "to"});
		Json::List named = valuesOf(arguments, PATHS);
		for(const Json& read : calledWith::readsIn(arguments)) named.push_back(read["file"]);
		Strings own;
		if(tool == "archive" || tool == "decode") own = {"to"};
		if(tool == "link") own = {"link", "target"};
		for(const Json& value : valuesOf(arguments, own)) named.push_back(value);
		if(named.empty() && tool == "snapshot") named.push_back(EVERYTHING);
		return named;
	}

	// Of a call that writes.
	Json::List writtenBy(const std::string& tool, const Json& arguments) {
		if(tool == "cp") return endsOf(arguments, {"to"});
		if(tool == "archive" && arguments["action"] == Json("create")) return valuesOf(arguments, {"archive"});
		if(tool == "archive" || tool == "decode") return valuesOf(arguments, {"to"});
		if(tool == "link") return valuesOf(arguments, {"link", "paths"});
		if(tool == "http") return valuesOf(arguments, {"save"});
		return namedBy(tool, arguments);
	}

	// Less the part that a glob, or the {1} of a rule and the {item} of a step, leaves open. A name may hold such a sign
	// itself; then more is taken than the path, which only makes a call wait.
	std::string fixedPart(const std::string& path) {
		const std::size_t open = path.find_first_of("*?[{");
		if(open == text::npos) return path;
		return files::folderOf(path.substr(0, open) + "x");
	}

	std::string baseOf(const Json& arguments) {
		if(!arguments["base"].isText() || arguments["base"].text().empty()) return ".";
		return arguments["base"].text();
	}

	// Where a path lies, and where it leads when it is a symlink. Of a path longer than the system takes, the nearest
	// folder above that is short enough: it stands for all below it, and the way up from the whole path takes minutes.
	Strings placesOf(const std::string& path) {
		const std::string plain = std::filesystem::path(path).lexically_normal().string();
		Strings places = {fileTree::located(fileTree::shortEnough(givenPath::tidy(plain)))};
		const std::optional<std::string> real = files::resolved(path);
		if(real && *real != places[0]) places.push_back(*real);
		return places;
	}

	// All of them, and the base in place of one that is no path.
	Strings placesOf(const Json::List& given, const std::string& base) {
		Strings places;
		for(const Json& value : given) {
			std::string path = base;
			if(value.isText()) path = givenPath::under(base, value.text());
			givenValue::append(places, placesOf(fixedPart(path)));
		}
		return givenValue::distinct(places);
	}

	// The folder of the repository around the one that a call of ft_git or ft_git_status works in.
	std::string repositoryOf(const Json& arguments) {
		std::string start = baseOf(arguments);
		if(arguments["dir"].isText()) start = givenPath::under(start, arguments["dir"].text());
		start = fileTree::shortEnough(files::resolved(start).value_or(start));
		std::string folder = start;
		while(!files::exists(folder + "/.git")) {
			const std::string above = files::folderOf(folder);
			if(above == folder) return start;
			folder = above;
		}
		return folder;
	}

	// The arguments that may name a path.
	Json withoutPayloads(const std::string& tool, const Json& arguments) {
		// Any key of ft_batch may be a file.
		if(tool == "batch") return arguments;
		Json kept = Json::object();
		for(const auto& [name, value] : arguments.fields()) {
			if(!text::isOneOf(name, PAYLOADS)) kept[name] = value;
		}
		return kept;
	}

	bool areOnOneBranch(const std::string& one, const std::string& other) {
		if(one == EVERYTHING || other == EVERYTHING) return true;
		return files::isAtOrInside(one, other) || files::isAtOrInside(other, one);
	}

	bool writesWhatIsNamed(const callOrder::reach& writer, const callOrder::reach& other) {
		return std::ranges::any_of(other.named, [&](const std::string& named) {
			return std::ranges::any_of(writer.written, [&](const std::string& written) {
				return areOnOneBranch(named, written);
			});
		});
	}

	// Whether the one writes what the other may read or write.
	bool writesUnder(const callOrder::reach& writer, const callOrder::reach& other) {
		if(writer.written.empty()) return false;
		return other.mayRunPrograms || writesWhatIsNamed(writer, other);
	}
}

callOrder::callOrder(toolTable tools, std::string defaultBase)
	: tools(std::move(tools)), defaultBase(std::move(defaultBase)) {}

callOrder::reach callOrder::reachOf(const Json& parameters) const {
	const std::string tool = mcpTool::stepName(parameters["name"].text());
	Json arguments = withoutPayloads(tool, pastedJson::orDecoded(parameters["arguments"]));
	if(!arguments.isObject()) arguments = Json::object();
	if(!defaultBase.empty()) givenValue::lendBase(arguments, Json::object({{"base", defaultBase}}));
	reach reached;
	const std::optional<ftError> failure = failureOf([&]() {
		if(text::isOneOf(tool, STEP_RUNNERS)) {
			addSteps(tool, arguments, reached);
		} else {
			addCall(tool, arguments, reached);
			reached.isWatching = tool == "wait";
		}
	});
	if(failure) {
		const Strings base = placesOf(baseOf(arguments));
		givenValue::append(reached.named, base);
		givenValue::append(reached.written, base);
	}
	return reached;
}

callOrder::reach callOrder::reachBeside(const reach& later, const reach& earlier) {
	if(!earlier.mayMakeLinks || !writesWhatIsNamed(earlier, later)) return later;
	reach widened = later;
	widened.named = {EVERYTHING};
	if(!later.written.empty()) widened.written = {EVERYTHING};
	return widened;
}

bool callOrder::hasToWait(const reach& later, const reach& earlier) {
	if(writesUnder(earlier, later)) return true;
	return !earlier.isWatching && writesUnder(later, earlier);
}

void callOrder::addCall(const std::string& tool, const Json& given, reach& reached) const {
	Json arguments = given;
	const mcpTool* const served = stepToolIn(tools, tool);
	if(served != nullptr) arguments = toolParameters(*served).named(given).arguments;
	if(runsProgram(tool, arguments)) reached.mayRunPrograms = true;
	const std::string base = baseOf(arguments);
	Strings named;
	Strings written;
	if(tool == "git" || tool == "git_status") {
		named = {repositoryOf(arguments)};
		if(writes(tool, arguments)) written = named;
	} else {
		named = placesOf(namedBy(tool, arguments), base);
		if(writes(tool, arguments)) {
			written = placesOf(writtenBy(tool, arguments), base);
			if(written.empty()) written = placesOf(base);
		}
	}
	givenValue::append(reached.named, named);
	givenValue::append(reached.named, written);
	givenValue::append(reached.written, written);
	if(!written.empty() && makesLinks(tool)) reached.mayMakeLinks = true;
}

// With a step that writes, all that the steps name counts as written: a step may write what another one names.
void callOrder::addSteps(const std::string& tool, const Json& arguments, reach& reached) const {
	reached.mayRunPrograms = true;
	std::vector<calledWith::call> steps;
	if(tool == "pipe") {
		steps = calledWith::calls("ft_pipe", arguments);
	} else {
		// A list of words is a program.
		Json step = pastedJson::orDecoded(arguments["step"]);
		if(!step.isObject()) return;
		givenValue::lendBase(step, arguments);
		steps.push_back({std::as_const(step)["tool"].text(), step});
	}
	for(const calledWith::call& step : steps) {
		const std::size_t writtenBefore = reached.written.size();
		addCall(mcpTool::stepName(step.tool), step.arguments, reached);
		if(reached.written.size() == writtenBefore) continue;
		// The files it is piped, or is given one after another, are not known here or stand beside the step.
		const std::string base = baseOf(step.arguments);
		if(step.arguments.has("pipe") || step.arguments.has("from")) givenValue::append(reached.named, placesOf(base));
		if(tool == "each") givenValue::append(reached.named, placesOf(valuesOf(arguments, {"items", "files"}), base));
	}
	reached.named = givenValue::distinct(reached.named);
	if(!reached.written.empty()) reached.written = reached.named;
}
