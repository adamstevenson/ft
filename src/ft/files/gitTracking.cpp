#include "gitTracking.h"

#include "files.h"
#include "gitQuery.h"

#include <algorithm>
#include <map>
#include <set>

namespace {
	// One command line holds them however long the names are.
	constexpr std::size_t NAMES_PER_QUESTION = 1000;

	// The names in a folder that git tracks; a folder is tracked when anything below it is.
	std::set<std::string> trackedNames(const std::string& folder, const Strings& names) {
		std::set<std::string> tracked;
		const std::size_t total = names.size();
		for(std::size_t from = 0; from < total; from += NAMES_PER_QUESTION) {
			const std::size_t end = std::min(total, from + NAMES_PER_QUESTION);
			Strings question = {"--literal-pathspecs", "ls-files", "-z", "--"};
			for(std::size_t index = from; index < end; index++) question.push_back(names[index]);
			for(const std::string& path : text::split(std::string(1, '\0'), gitQuery::in(folder, question).output)) {
				tracked.insert(path.substr(0, path.find('/')));
			}
		}
		return tracked;
	}
}

Strings gitTracking::trackedOf(const Strings& paths) {
	std::map<std::string, Strings> namesIn;
	for(const std::string& path : paths) namesIn[files::folderOf(path)].push_back(files::nameOf(path));
	std::map<std::string, std::set<std::string>> trackedIn;
	for(const auto& [folder, names] : namesIn) trackedIn[folder] = trackedNames(folder, names);
	Strings tracked;
	for(const std::string& path : paths) {
		if(trackedIn[files::folderOf(path)].contains(files::nameOf(path))) tracked.push_back(path);
	}
	return tracked;
}
