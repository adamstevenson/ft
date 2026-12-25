#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "givenPath.h"
#include "plannedTree.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <unordered_set>

namespace {
	void requireFolder(const std::string& existing, const std::string& path) {
		if(files::isFolder(existing)) return;
		const std::string shown = shownPath::of(path);
		if(existing == path) fail(shown + " is a file, not a folder; nothing was created");
		fail(shownPath::of(existing) + " is a file, so " + shown + " cannot be a folder; nothing was created");
	}

	// The path as named from the folder above it, whole when that is the working folder and not named.
	std::string partBelow(const std::string& existing, const std::string& path) {
		const std::string above = text::trimRight(existing, "/") + "/";
		if(text::startsWith(path, above)) return path.substr(above.size());
		return path;
	}

	// How many folders creating the path makes: the missing ones from its nearest existing
	// ancestor down. That ancestor has to be a folder.
	std::size_t missingFolders(const std::string& path) {
		const std::string existing = fileTree::nearestExisting(path);
		requireFolder(existing, path);
		if(existing == path) return 0;
		const plannedTree unchanged;
		std::unordered_set<std::string> missing;
		std::string place = text::trimRight(unchanged.endOf(existing), "/");
		// A path can come back to a folder, as new/../new/deep does, or to one that is there.
		for(const std::string& part : text::split("/", partBelow(existing, path))) {
			if(part.empty() || part == ".") continue;
			if(part == "..") {
				place = place.substr(0, place.rfind('/'));
				continue;
			}
			place += "/" + part;
			if(fileTree::occupied(place)) {
				requireFolder(place, path);
				place = text::trimRight(unchanged.endOf(place), "/");
			} else {
				missing.insert(place);
			}
		}
		return missing.size();
	}

	// Made as folders of their names, flags of the system's mkdir would be a nuisance to remove.
	void refuseFlags(const Strings& arguments, const Strings& paths) {
		if(std::find(arguments.begin(), arguments.end(), "--") != arguments.end()) return;
		for(const std::string& path : paths) {
			if(!text::startsWith(path, "-")) continue;
			fail("'" + path + "' looks like a flag, and ft mkdir takes none; write ./" + path
				+ " for a folder of that name");
		}
	}

	// What was done, in a sentence.
	std::string create(const std::string& path, std::size_t newFolders) {
		const std::string shown = shownPath::of(path);
		if(newFolders == 0) return shown + " already existed";
		if(!files::makeFolder(path, 0777, true)) fail("cannot create " + shown + ": " + files::lastProblem());
		return "created " + shown + " (" + quantity::of(newFolders, "new folder", "new folders") + ")";
	}

	class mkdirCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::mkdir() {
	return std::make_unique<mkdirCommand>();
}

std::string mkdirCommand::name() const {
	return "mkdir";
}

std::string mkdirCommand::summary() const {
	return "create folders and their missing parents, saying which were new";
}

std::string mkdirCommand::helpText() const {
	return "usage: ft mkdir <path...>\n\n"
		"Creates each folder and any missing parents, like mkdir -p, and says per path\n"
		"how many folders were new, or that it already existed. A path that is a file,\n"
		"or lies under one, refuses the whole call before anything is created.\n";
}

Json mkdirCommand::spec() const {
	return Json::object({
		{"tool", "mkdir"},
		{"input", nullptr},
		{"data", "path"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/made/deeper"})}, {"expect", "result"}})})},
		{"description", "Create folders with their missing parents (mkdir -p). "
			"Refuses, creating nothing, when a path or a parent is a file."},
		{"params", Json::object({
			{"paths", Json::object({{"type", "array"}, {"cli", "positional"}, {"path", true}, {"required", true},
				{"terse", true},
				{"description", "Folders to create"}})},
			{"parents", Json::object({{"type", "boolean"}, {"cli", "--parents"}, {"aliases", Json::list({"-p"})},
				{"hidden", true}, {"description", "Always on, and taken as mkdir -p is typed from habit"}})},
		})},
		{"records", true},
	});
}

int mkdirCommand::run(const Strings& arguments) {
	const Strings given = argParser::parseSpec(spec(), arguments).positional;
	if(given.empty()) fail("usage: ft mkdir <path...>");
	refuseFlags(arguments, given);
	orderedMap<std::string, std::size_t> missingBefore;
	for(const std::string& path : given) {
		if(path.empty()) fail("the folder name is empty; nothing was created");
		givenPath::requireCreatable(path);
		missingBefore[givenPath::tidy(path)] = missingFolders(givenPath::tidy(path));
	}
	Strings sentences;
	std::size_t total = 0;
	for(const auto& [path, before] : missingBefore) {
		// Counted again: an earlier path of the call can have made this one's parents, or all of it.
		const std::size_t newFolders = missingFolders(path);
		total += newFolders;
		if(before > 0 && newFolders == 0) {
			sentences.push_back("created " + shownPath::of(path) + " with an earlier path");
		} else {
			sentences.push_back(create(path, newFolders));
		}
	}
	if(sentences.size() == 1) {
		ftReport::verdict(sentences[0] + ftReport::DONE);
	} else {
		ftReport::verdict(quantity::of(total, "folder", "folders") + " created for "
			+ quantity::of(sentences.size(), "path", "paths") + ftReport::DONE);
	}
	std::size_t row = 0;
	for(const auto& [path, before] : missingBefore) {
		std::string shown;
		if(sentences.size() > 1) shown = sentences[row] + "\n";
		ftReport::row(shown, shownPath::whole(path) + "\n");
		ftReport::file(path);
		row++;
	}
	return FT_OK;
}
