#include "absentPaths.h"

#include "files.h"
#include "orderedMap.h"
#include "shownPath.h"

#include <cerrno>

namespace {
	// Why the system shows nothing at the path, '' when nothing is there, as at one longer than the system takes.
	std::string obstacleAt(const std::string& path) {
		if(files::linkStatus(path)) return "";
		if(errno == ENOENT || errno == ENOTDIR || errno == ENAMETOOLONG) return "";
		return files::lastProblem();
	}
}

std::string absentPaths::words(const Strings& paths, const std::string& nothing) {
	orderedMap<std::string, Strings> pathsByObstacle;
	for(const std::string& path : paths) pathsByObstacle[obstacleAt(path)].push_back(shownPath::of(path));
	Strings reasons;
	for(const auto& [obstacle, shown] : pathsByObstacle) {
		const std::string listed = text::join(", ", shown);
		if(obstacle.empty()) {
			reasons.push_back(nothing + ": " + listed);
		} else {
			reasons.push_back("cannot look at " + listed + ": " + obstacle);
		}
	}
	return text::join("; ", reasons);
}
