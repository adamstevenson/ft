#include "absentPaths.h"
#include "argParser.h"
#include "commands.h"
#include "distinctPlaces.h"
#include "emptyRule.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "listingNotes.h"
#include "pathGlob.h"
#include "ruleSelection.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	// Each file once, however its path is spelled.
	Strings withoutRepeats(const Strings& given) {
		distinctPlaces places;
		Strings paths;
		for(const std::string& path : given) {
			if(places.add(path)) paths.push_back(path);
		}
		return paths;
	}

	bool holdsAnything(const std::string& folder) {
		return !files::names(folder).value_or(Strings()).empty();
	}

	std::string missingWords(const Strings& missing) {
		const std::string words = absentPaths::words(missing, "no such file");
		if(!std::any_of(missing.begin(), missing.end(), pathGlob::isPattern)) return words;
		return words + " (ft rm takes no glob: give the folder, with --name \"*.txt\" for the files in it)";
	}

	// Every folder that holds anything and every missing file among the paths, named in one refusal
	// before anything is deleted. An empty folder is deleted like a file: there is no tree to lose.
	void refuseUndeletable(const Strings& paths) {
		Strings folders;
		Strings missing;
		for(const std::string& path : paths) {
			if(fileTree::isFolder(path)) {
				if(holdsAnything(path)) folders.push_back(path);
			} else if(!fileTree::occupied(path)) {
				missing.push_back(path);
			}
		}
		if(folders.empty() && missing.empty()) return;
		if(paths.size() == 1 && missing.empty()) {
			fail(shownPath::onOneLine(paths[0])
				+ " is a directory that holds files — ft rm deletes files and empty folders, not a tree");
		}
		if(paths.size() == 1) fail(missingWords(missing));
		Strings problems;
		if(!missing.empty()) problems.push_back(missingWords(missing));
		if(!folders.empty()) {
			problems.push_back("a directory that holds files, which ft rm never deletes: " + text::join(", ", folders));
		}
		fail(shownPath::onOneLine(text::join("; ", problems)) + "; nothing was deleted");
	}

	bool isDeleted(const std::string& path) {
		if(fileTree::isFolder(path)) return files::removeFolder(path);
		return files::removeFile(path);
	}

	void deleteAll(const Strings& paths) {
		const std::string total = std::to_string(paths.size());
		std::size_t done = 0;
		for(const std::string& path : paths) {
			if(!isDeleted(path)) {
				fail("cannot delete " + shownPath::onOneLine(path) + " after deleting " + std::to_string(done)
					+ " of " + total + ": " + files::lastProblem());
			}
			done++;
		}
	}

	std::string countedFiles(const Strings& paths) {
		return quantity::of(paths.size(), "file", "files");
	}

	// rm by rule: the files the rule selects in the folders given, deleted all or none and each listed, so
	// the count is read off the answer rather than counted again.
	int deleteSelected(ruleSelection selection, const Strings& given) {
		const Strings paths = selection.pick(given);
		if(paths.empty()) return ftReport::noResult(selection.nothingSentence("deleted"));
		refuseUndeletable(paths);
		deleteAll(paths);
		ftReport::verdict(nameLookAlikes::verdict("deleted " + countedFiles(paths) + " " + selection.described(), paths));
		for(const std::string& path : paths) ftReport::row(shownPath::of(path) + "\n", path + "\n");
		selection.notes();
		return FT_OK;
	}

	class rmCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::rm() {
	return std::make_unique<rmCommand>();
}

std::string rmCommand::name() const {
	return "rm";
}

std::string rmCommand::summary() const {
	return "delete files and empty folders, never a tree";
}

std::string rmCommand::helpText() const {
	return "usage: ft rm <file...>   or   ft rm [--name <glob>] [--regex <pcre>] [--recursive] <folder...>\n\n"
		"Deletes the files named. To remove TEXT inside a file use ft batch with a\n"
		"delete op, which is anchored and atomic. With --name or --regex the paths are\n"
		"folders, and the files in them whose name matches (folders never) are deleted\n"
		"and listed; --recursive selects below them too, and without it the matches\n"
		"below are named in a note. A rule that matches nothing exits 2.\n\n"
		"RULES:\n"
		"  1. A directory that holds anything is refused — ft rm deletes files and\n"
		"     empty folders, never a tree.\n"
		"  2. Every path is checked before any is deleted: a missing file or a folder\n"
		"     refuses the whole call, naming each, and nothing is deleted.\n"
		"  3. The deletion is immediate and cannot be undone; there is no trash.\n\n"
		+ argParser::optionsHelp(spec());
}

Json rmCommand::spec() const {
	return Json::object({
		{"tool", "rm"},
		{"records", true},
		{"synonyms", Json::object({{"path", "file"}})},
		{"input", nullptr},
		{"data", "path"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/notes.txt"})}, {"expect", "result"}})})},
		{"description", "Delete files and empty folders (rm, rmdir); a missing file or a folder holding anything "
			"refuses the whole call. files=[\"d\"] with name or regex (name PCRE) deletes and lists d's "
			"matching files (recursive=true: below too)."
			+ toolMentions::advice(" Text inside a file: ft_batch delete.")},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"terse", true},
				{"description", "The file to delete"}})},
			{"files", Json::object({{"type", "array"}, {"cli", "positional"}, {"path", true}, {"terse", true},
				{"description", "Several files, deleted all or none"}})},
		}).with(ruleSelection::params())},
		{"requiredOneOf", Json::list({"file", "files"})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
	});
}

int rmCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const Strings paths = withoutRepeats(parsed.positional);
	if(paths.empty()) fail("usage: ft rm <file...>");
	if(ruleSelection::asked(parsed.flags)) {
		emptyRule::refuse(parsed.flags);
		return deleteSelected(ruleSelection(parsed.flags), paths);
	}
	refuseUndeletable(paths);
	const bool isOneFolder = paths.size() == 1 && fileTree::isFolder(paths[0]);
	deleteAll(paths);
	if(isOneFolder) {
		ftReport::verdict(paths[0] + ": deleted the empty folder" + ftReport::DONE);
	} else if(paths.size() == 1) {
		ftReport::verdict(paths[0] + ": deleted" + ftReport::DONE);
	} else {
		const std::string change = "deleted " + countedFiles(paths) + ": " + briefList::ofPaths(paths);
		ftReport::verdict(nameLookAlikes::verdict(change, paths));
	}
	for(const std::string& path : paths) ftReport::row("", path + "\n");
	return FT_OK;
}
