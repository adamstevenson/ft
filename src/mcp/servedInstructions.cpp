#include "servedInstructions.h"

#include "ftSchema.h"
#include "outputFilter.h"
#include "pipeTool.h"
#include "toolGroups.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

const Strings servedInstructions::ALWAYS_LOADED = {"show", "write", "ls", "find", "grep", "batch", "pipe"};

namespace {
	const Strings EDITORS = {"batch", "write", "replace"};
	// Those named first among the deferred tools, as an example of how to load some.
	const Strings LOADED_EXAMPLES = {"http", "tally"};
	constexpr std::size_t EXAMPLES = 2;
	const Strings SELECTORS = {"name", "iname", "size", "type", "exclude"};
	// A tool that takes one of these picks files, and means by the selectors what every such tool means by them.
	const Strings PICKING = {"iname", "exclude", "regex"};

	bool isServed(const std::string& tool) {
		return !toolMentions::isHidden(tool);
	}

	bool servesAny(const Strings& tools) {
		return std::any_of(tools.begin(), tools.end(), isServed);
	}

	Strings fullNames(const Strings& tools) {
		Strings names;
		for(const std::string& tool : tools) names.push_back("ft_" + tool);
		return names;
	}

	// Few users have a relay, so the set is whole without ft_rs.
	std::string openingSentence() {
		const Strings tools = toolGroups::toolNames();
		const bool isWhole = std::all_of(tools.begin(), tools.end(),
			[](const std::string& tool) { return tool == toolGroups::RELAYED || isServed(tool); });
		if(isWhole) return "The ft tools replace the shell.";
		return "Use the ft tools in place of the shell commands they cover.";
	}

	std::string alwaysLoadedSentence() {
		const Strings tools = toolMentions::shown(servedInstructions::ALWAYS_LOADED);
		if(tools.empty()) return "";
		return "Always loaded: " + text::join(", ", fullNames(tools)) + ".";
	}

	std::string stepExceptions() {
		Strings exceptions;
		if(servesAny(EDITORS)) exceptions.push_back("the editors");
		for(const std::string& tool : toolMentions::shown({"rm", toolGroups::RELAYED})) exceptions.push_back(tool);
		if(exceptions.empty()) return "";
		return " but " + briefList::joined(exceptions);
	}

	bool takesAny(const mcpTool& tool, const Strings& names) {
		return std::any_of(names.begin(), names.end(), [&](const std::string& name) { return tool.takes(name); });
	}

	// Whether a tool that can be a step takes a set of files; the editors and rm take files by name alone.
	bool servesFileSets(const toolTable& tools) {
		return std::any_of(tools.begin(), tools.end(), [](const std::shared_ptr<const mcpTool>& tool) {
			return !pipeTool::refuses(mcpTool::stepName(tool->name)) && takesAny(*tool, sharedParams::FILE_SETS);
		});
	}

	// The parameters that take a list a pipe can fill, " (urls, targets, paths)".
	std::string pipedLists(const toolTable& tools) {
		Strings lists;
		if(isServed("http")) lists.push_back("urls");
		if(isServed("reach")) lists.push_back("targets");
		if(servesFileSets(tools)) lists.push_back("paths");
		if(lists.empty()) return "";
		return " (" + text::join(", ", lists) + ")";
	}

	std::string pipeSentences(const toolTable& tools) {
		if(!isServed("pipe")) return "";
		return "Read the task, then ask independent questions in ONE ft_pipe call, a step each: a step names any ft tool"
			+ stepExceptions() + ", loaded or not, with no ToolSearch, and ft_pipe's description lists every tool's "
			"parameters. Dependent steps go in the same call: piped lines fill the next tool's list" + pipedLists(tools)
			+ ", and as/from names an output for a later step.";
	}

	Strings loadedExamples() {
		Strings examples = toolMentions::shown(LOADED_EXAMPLES);
		for(const std::string& tool : toolMentions::shown(toolGroups::toolNames())) {
			const bool isNamed = text::isOneOf(tool, examples) || text::isOneOf(tool, servedInstructions::ALWAYS_LOADED);
			if(examples.size() < EXAMPLES && !isNamed) examples.push_back(tool);
		}
		return examples;
	}

	std::string loadingSentence() {
		const Strings examples = loadedExamples();
		if(examples.empty()) return "";
		std::string lead = "Load the tools you need";
		if(isServed("pipe")) lead = "Load a tool only to call it directly";
		return lead + ", all in ONE ToolSearch call (select:" + text::join(",", fullNames(examples))
			+ ",...); a tool called unloaded is refused.";
	}

	std::string fileSetsWords(const toolTable& tools) {
		if(!servesFileSets(tools)) return "";
		const std::string words = "paths and files are interchangeable and take files, folders or globs";
		Strings exceptions;
		const std::string globless = toolMentions::advice("", ", ",
			{"ft_replace", "ft_rm", "ft_archive", "ft_df", "ft_mkdir"});
		if(!globless.empty()) exceptions.push_back(globless + ": no globs");
		const std::string folderless = toolMentions::advice("ft_show: no folders");
		if(!folderless.empty()) exceptions.push_back(folderless);
		if(exceptions.empty()) return words;
		return words + " (" + text::join("; ", exceptions) + ")";
	}

	std::string selectorsWords(const toolTable& tools) {
		Strings selectors;
		for(const std::string& name : SELECTORS) {
			const bool isTaken = std::any_of(tools.begin(), tools.end(),
				[&](const auto& tool) { return tool->takes(name) && takesAny(*tool, PICKING); });
			if(isTaken) selectors.push_back(name);
		}
		if(selectors.empty()) return "";
		std::string verb = " pick";
		if(selectors.size() == 1) verb = " picks";
		std::string model = " files as in ft_find";
		if(!isServed("find")) model = " files as the options of find do";
		return briefList::joined(selectors) + verb + model;
	}

	// Their schemas leave the shared parameters without a description, so each that a served tool takes is told here.
	std::string sharedParametersSentence(const toolTable& tools) {
		const auto isTaken = [&](const std::string& name) {
			return std::any_of(tools.begin(), tools.end(), [&](const auto& tool) { return tool->takes(name); });
		};
		Strings meanings;
		if(isTaken("base")) meanings.push_back("base is the absolute folder relative paths resolve against");
		meanings.push_back(fileSetsWords(tools));
		meanings.push_back(selectorsWords(tools));
		const bool isFiltered = std::any_of(tools.begin(), tools.end(),
			[](const auto& tool) { return outputFilter::appliesTo(*tool); });
		if(isFiltered) {
			meanings.push_back("filter is a PCRE that keeps only the matching result lines (the first, summary line "
				"stays)");
		}
		std::erase(meanings, "");
		if(meanings.empty()) return "";
		return "Shared parameters mean the same in every tool: " + text::join("; ", meanings) + ".";
	}

	std::string countingSentence() {
		const std::string counters = toolMentions::advice("Counting or totals: ", ", ",
			{"ft_tally counts values", "ft_stats sums and averages"});
		if(counters.empty()) return "";
		return counters + "; access logs by field, not regex: field=ip where=status>=500; do not read the lines and count "
			"them yourself.";
	}

	std::string portSentence() {
		if(!isServed("reach")) return toolMentions::advice("Which ports something listens on here: ft_port.");
		const std::string listening = toolMentions::advice(" (ft_port shows what listens here)");
		return "Does a port accept connections: ft_reach" + listening + ".";
	}

	std::string targetsSentence() {
		const std::string lists = toolMentions::advice("Give a tool every target at once (", ", ",
			{"ft_http urls", "ft_reach targets", "ft_show files or reads"});
		if(lists.empty()) return "Give a tool every target at once; other calls go in the same turn.";
		return lists + "); other calls go in the same turn.";
	}

	std::string finalitySentence() {
		Strings changes;
		if(servesAny(EDITORS)) changes.push_back("write");
		if(isServed("mv")) changes.push_back("move");
		if(isServed("cp")) changes.push_back("copy");
		if(isServed("rm")) changes.push_back("delete");
		if(isServed("kill")) changes.push_back("kill");
		if(isServed("job")) changes.push_back("stop");
		if(changes.empty()) return "";
		const std::string last = changes.back();
		changes.pop_back();
		std::string named = last;
		if(!changes.empty()) named = text::join(", ", changes) + " or " + last;
		return "A " + named + " that says it succeeded is final: do not check it.";
	}
}

std::string servedInstructions::text(const toolTable& tools) {
	Strings sentences = {
		openingSentence(),
		alwaysLoadedSentence(),
		pipeSentences(tools),
		loadingSentence(),
		sharedParametersSentence(tools),
		"Every result you take in is paid for on every later turn: ask for the answer, not the raw data.",
		countingSentence(),
		toolMentions::advice("Duplicate files: ft_hash compare=true."),
		toolMentions::advice("Epoch dates and spans: ft_time."),
		portSentence(),
		targetsSentence(),
		finalitySentence(),
		"Prefer the purpose-built tool to a script.",
		toolMentions::advice("Who holds a file open, deleted files still taking space: ft_ps holding=[...], deleted=true."),
	};
	std::erase(sentences, "");
	return text::join(" ", sentences);
}
