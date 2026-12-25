#include "openFilesReports.h"

#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "openFiles.h"
#include "processContext.h"
#include "procTable.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <set>

namespace {
	constexpr std::size_t DELETED_SHOWN = 50;
	const Strings WRITING = {"w", "rw", "append", "rw append"};

	Strings distinctTargets(const std::vector<openHandle>& handles) {
		orderedMap<std::string, bool> targets;
		for(const openHandle& handle : handles) targets[handle.target] = true;
		return targets.keys();
	}

	// "2 processes hold app.log open, 1 writing; pid 812 holds a write lock"
	std::string holdersSentence(const std::vector<openHandle>& handles, const Strings& targets, const pathScope& scope,
		const std::vector<fileLock>& locks) {
		std::set<long long> pids;
		std::set<long long> writers;
		for(const openHandle& handle : handles) {
			pids.insert(handle.pid);
			if(text::isOneOf(handle.mode, WRITING)) writers.insert(handle.pid);
		}
		std::string held = shownPath::of(targets[0]) + " open";
		if(targets.size() > 1) held = std::to_string(targets.size()) + " paths open in " + scope.described();
		std::string verb = " hold ";
		if(pids.size() == 1) verb = " holds ";
		std::string writing = "none writing";
		if(!writers.empty()) writing = std::to_string(writers.size()) + " writing";
		std::string sentence = procTable::counted(pids.size()) + verb + held + ", " + writing;
		for(const fileLock& lock : locks) sentence += "; " + fileLocks::brief(lock);
		return sentence;
	}

	// "  (up 2h05m in /srv/app)" after a holder: whether it is the process just started, and where.
	std::string holderContext(long long pid) {
		const std::optional<runningProcess> process = procTable::byPid(pid);
		if(!process) return "";
		return "  (" + processContext::of(pid, process->started) + ")";
	}

	void holderRow(const openHandle& handle) {
		const std::string shown = text::format("%8lld  %5s  %-9s  ", handle.pid, handle.fd.c_str(), handle.mode.c_str())
			+ shownPath::of(handle.target) + "  " + procTable::shownCommand(handle.pid) + holderContext(handle.pid);
		ftReport::row(shown + "\n",
			std::to_string(handle.pid) + "\t" + handle.target + "\t" + handle.mode + "\t" + handle.fd + "\n");
		if(files::isFile(handle.target)) ftReport::file(handle.target);
	}

	// "3 deleted files are still held open, keeping 4.1MB on disk; ...": a file held by several descriptors
	// or processes is one file and takes its space once.
	std::string deletedSentence(const std::vector<openHandle>& handles) {
		std::set<std::string> inodes;
		for(const openHandle& handle : handles) inodes.insert(handle.inode);
		std::string held = std::to_string(inodes.size()) + " deleted files are still held open";
		std::string holders = "their processes";
		if(inodes.size() == 1) {
			held = "1 deleted file is still held open";
			holders = "its process";
		}
		return held + ", keeping " + byteSize::label(openFiles::keptBytes(handles)) + " on disk; "
			"ending or restarting " + holders
			+ " frees it";
	}

	void deletedRow(const openHandle& handle) {
		const std::string mode = openFiles::descriptorMode(handle.pid, handle.fd);
		const std::string shown = text::format("%9s  %8lld  %5s  %-9s  ", byteSize::label(handle.bytes).c_str(),
			handle.pid, handle.fd.c_str(), mode.c_str()) + shownPath::of(handle.original) + "  "
			+ procTable::shownCommand(handle.pid);
		ftReport::row(shown + "\n",
			handle.original + "\t" + std::to_string(handle.bytes) + "\t" + std::to_string(handle.pid) + "\n");
	}
}

bool askedHolders::cover(long long holder) const {
	if(pid && holder != *pid) return false;
	return !matching || holdsPid(*matching, holder);
}

int fileHoldersReport::print(const pathScope& scope, const askedHolders& asked) {
	const openFiles scan = openFiles::scan();
	std::vector<openHandle> handles = scan.on(scope);
	std::erase_if(handles, [&](const openHandle& handle) { return !asked.cover(handle.pid); });
	if(handles.empty()) {
		std::string who = "nobody";
		if(!asked.words.empty()) who = "no process" + asked.words;
		return ftReport::noResult(who + " has " + scope.described() + " open" + scan.hiddenWords());
	}
	const Strings targets = distinctTargets(handles);
	std::vector<fileLock> locks = fileLocks::on(targets);
	std::erase_if(locks, [&](const fileLock& lock) { return !asked.cover(lock.pid); });
	ftReport::verdict(holdersSentence(handles, targets, scope, locks));
	for(const openHandle& handle : handles) holderRow(handle);
	for(const fileLock& lock : locks) ftReport::label("lock: " + fileLocks::text(lock) + "\n");
	if(scan.hidden() > 0) ftReport::note(scan.hiddenText());
	return FT_OK;
}

int deletedFilesReport::print(const pathScope& scope, const askedHolders& asked) {
	const openFiles scan = openFiles::scan();
	std::vector<openHandle> handles = scan.deleted(scope);
	std::erase_if(handles, [&](const openHandle& handle) { return !asked.cover(handle.pid); });
	if(handles.empty()) {
		std::string where;
		if(!scope.isEverything()) where = " in " + scope.described();
		std::string held = " is held open";
		if(!asked.words.empty()) held += " by a process" + asked.words;
		return ftReport::noResult("no deleted file" + where + held + scan.hiddenWords());
	}
	ftReport::verdict(deletedSentence(handles));
	const auto isLarger = [](const openHandle& left, const openHandle& right) { return left.bytes > right.bytes; };
	std::stable_sort(handles.begin(), handles.end(), isLarger);
	const std::size_t shown = std::min(handles.size(), DELETED_SHOWN);
	for(std::size_t index = 0; index < shown; index++) deletedRow(handles[index]);
	const std::size_t more = handles.size() - shown;
	if(more > 0) ftReport::note(std::to_string(more) + " more held open");
	if(scan.hidden() > 0) ftReport::note(scan.hiddenText());
	return FT_OK;
}
