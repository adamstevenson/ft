#include "currentFiles.h"

#include "fileDigests.h"
#include "files.h"
#include "pathKind.h"

#include <algorithm>
#include <unordered_set>

namespace {
	const std::string ALGORITHM = "sha256";
}

std::string judgedFile::detail() const {
	if(state != fileState::unread) return file.detail(state);
	return " (cannot be read: " + problem + ", so its content was not compared)";
}

currentFiles::currentFiles(const std::vector<snapshotFile>& saved) {
	std::unordered_set<std::string> looked;
	std::unordered_set<std::string> chosen;
	Strings toRead;
	for(const snapshotFile& file : saved) {
		if(looked.insert(file.path).second) {
			const std::optional<struct stat> status = files::linkStatus(file.path);
			if(status && pathKind::isFile(*status) && file.linkAbove().empty()) present[file.path] = {*status, "", ""};
		}
		const auto found = present.find(file.path);
		if(found == present.end() || found->second.status.st_size != file.size) continue;
		if(chosen.insert(file.path).second) toRead.push_back(file.path);
	}
	readContents(toRead);
}

void currentFiles::readContents(const Strings& paths) {
	std::vector<digestJob> jobs;
	for(const std::string& path : paths) {
		jobs.push_back({path, ALGORITHM, static_cast<long long>(present.at(path).status.st_size)});
	}
	const std::vector<fileDigest> digests = fileDigests::of(jobs);
	for(std::size_t index = 0; index < digests.size(); index++) {
		presentFile& read = present.at(paths[index]);
		read.sha256 = digests[index].hex;
		read.problem = digests[index].problem;
	}
}

judgedFiles currentFiles::judged(const std::vector<snapshotFile>& files) const {
	judgedFiles outcomes;
	for(const snapshotFile& file : files) outcomes.push_back(judged(file));
	return outcomes;
}

long long currentFiles::alteredCount(const judgedFiles& outcomes) {
	const auto altered = std::count_if(outcomes.begin(), outcomes.end(),
		[](const judgedFile& outcome) { return snapshotFile::isAltered(outcome.state); });
	return altered - unreadCount(outcomes);
}

long long currentFiles::unreadCount(const judgedFiles& outcomes) {
	return std::count_if(outcomes.begin(), outcomes.end(),
		[](const judgedFile& outcome) { return outcome.state == fileState::unread; });
}

judgedFile currentFiles::judged(const snapshotFile& file) const {
	const auto found = present.find(file.path);
	if(found == present.end()) return {file, fileState::deleted, ""};
	const fileState state = stateOf(file, found->second);
	if(state != fileState::unread) return {file, state, ""};
	return {file, state, found->second.problem};
}

fileState currentFiles::stateOf(const snapshotFile& file, const presentFile& now) {
	if(now.status.st_size != file.size) return fileState::changed;
	if(!now.problem.empty()) return fileState::unread;
	if(now.sha256 != file.sha256) return fileState::changed;
	if(pathKind::modeOf(now.status) != file.mode) return fileState::mode;
	if(file.modified && now.status.st_mtime != *file.modified) return fileState::touched;
	return fileState::same;
}
