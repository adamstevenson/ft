#include "processReports.h"

#include "callSession.h"
#include "fail.h"
#include "files.h"
#include "folderProcesses.h"
#include "ftReport.h"
#include "processSubject.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <unistd.h>
#include <unordered_set>

namespace {
	// Every process at one moment, less the commands, which are read for the processes a report shows.
	struct processSnapshot {
		std::unordered_map<long long, runningProcess> byPid;
		std::unordered_map<long long, Pids> children;

		processSnapshot() {
			for(const runningProcess& process : procTable::everyone()) {
				byPid[process.pid] = process;
				children[process.parent].push_back(process.pid);
			}
		}

		Pids childrenOf(long long pid) const {
			const auto found = children.find(pid);
			if(found == children.end()) return {};
			return found->second;
		}
	};

	runningProcess withCommand(runningProcess process) {
		process.command = procTable::commandOrName(process.pid);
		return process;
	}

	struct treeEntry {
		runningProcess process;
		std::size_t depth = 0;
	};

	using Tree = std::vector<treeEntry>;

	// Depth-first from the root, children in pid order; this ft process is left out. The processes were not all read at
	// one instant, so when a pid is given out again meanwhile, two can each name the other as its parent.
	Tree treeUnder(const processSnapshot& snapshot, long long rootPid) {
		Tree tree;
		std::unordered_set<long long> listed;
		std::vector<std::pair<long long, std::size_t>> pending = {{rootPid, 0}};
		while(!pending.empty()) {
			const auto [pid, depth] = pending.back();
			pending.pop_back();
			const auto found = snapshot.byPid.find(pid);
			if(found == snapshot.byPid.end() || pid == ::getpid() || !listed.insert(pid).second) continue;
			tree.push_back({withCommand(found->second), depth});
			Pids children = snapshot.childrenOf(pid);
			std::sort(children.rbegin(), children.rend());
			for(const long long child : children) pending.emplace_back(child, depth + 1);
		}
		return tree;
	}

	// The matching processes and every process above them, so each match keeps its place in the tree. This call and its
	// callers never match: their command lines hold the pattern itself, so they would answer for it.
	Tree branchesMatching(const Tree& tree, commandPattern& pattern, const Pids& ownLine) {
		std::unordered_map<long long, long long> parents;
		for(const treeEntry& entry : tree) parents[entry.process.pid] = entry.process.parent;
		std::unordered_set<long long> kept;
		for(const treeEntry& entry : tree) {
			long long pid = entry.process.pid;
			if(holdsPid(ownLine, pid) || pattern.matchedBy(pid, entry.process.command).empty()) continue;
			while(parents.contains(pid) && kept.insert(pid).second) pid = parents[pid];
		}
		Tree branches;
		std::copy_if(tree.begin(), tree.end(), std::back_inserter(branches), [&](const treeEntry& entry) {
			return kept.contains(entry.process.pid);
		});
		return branches;
	}

	std::string treeLine(const treeEntry& entry, const Pids& ownLine, std::size_t clip) {
		std::string line = text::repeat("  ", static_cast<long long>(entry.depth)) + std::to_string(entry.process.pid) + "  "
			+ duration::age(wallClock::now() - entry.process.started) + "  " + utf8Text::clipped(entry.process.command, clip);
		if(procTable::hasExited(entry.process)) line += "  (exited, not yet collected by its parent)";
		if(holdsPid(ownLine, entry.process.pid)) line += "  (this call)";
		return line + "\n";
	}

	// pid, parent, depth, age in seconds and the whole command line, tab-separated.
	std::string treeRecord(const treeEntry& entry) {
		return text::join("\t", {std::to_string(entry.process.pid),
			std::to_string(entry.process.parent), std::to_string(entry.depth),
			std::to_string(wallClock::now() - entry.process.started), entry.process.command}) + "\n";
	}

	// The heading names the tree with its size.
	int printTree(const Tree& tree, processView& view, const std::string& heading,
		const std::string& nothingMatched) {
		const Pids ownLine = procTable::ownLine();
		Tree shown = tree;
		std::string verdict = heading;
		if(view.pattern.isGiven()) {
			shown = branchesMatching(tree, view.pattern, ownLine);
			verdict += "; " + std::to_string(shown.size()) + " shown: the matches and the processes above them";
		}
		if(shown.empty()) return ftReport::noResult(nothingMatched + view.pattern.uncheckedClause());
		ftReport::verdict(verdict);
		const std::size_t count = std::min(view.limit, shown.size());
		for(std::size_t index = 0; index < count; index++) {
			ftReport::row(treeLine(shown[index], ownLine, view.clip), treeRecord(shown[index]));
		}
		if(shown.size() > count) ftReport::note(std::to_string(shown.size() - count) + " more; limit=N shows more");
		view.pattern.noteUnchecked();
		return FT_OK;
	}

	struct session {
		runningProcess root;
		// Nothing when this user may not read it.
		std::optional<std::string> folder;
		// This call and what called it.
		Pids ownLine;
	};

	ListedProcesses startedBy(const session& asked, const processSnapshot& snapshot, commandPattern& pattern) {
		ListedProcesses started;
		for(const treeEntry& entry : treeUnder(snapshot, asked.root.pid)) {
			if(entry.process.pid == asked.root.pid || holdsPid(asked.ownLine, entry.process.pid)) continue;
			const std::string matched = pattern.matchedBy(entry.process.pid, entry.process.command);
			if(!pattern.isGiven() || !matched.empty()) started.push_back({entry.process, matched});
		}
		return started;
	}

	struct orphan {
		runningProcess process;
		// Nothing when this user may not read it.
		std::optional<std::string> folder;
	};

	bool tiesTo(const orphan& found, const std::string& folder) {
		if(found.folder && files::isAtOrInside(*found.folder, folder)) return true;
		return folderProcesses::isNamedIn(found.process.command, folder);
	}

	// None without the session's folder, as they cannot be told from another session's then.
	std::vector<orphan> orphansOf(const session& asked, const processSnapshot& snapshot, commandPattern& pattern) {
		std::vector<orphan> orphans;
		if(!asked.folder) return orphans;
		for(const long long pid : snapshot.childrenOf(1)) {
			orphan suspect = {snapshot.byPid.at(pid), std::nullopt};
			if(suspect.process.started < asked.root.started || holdsPid(asked.ownLine, pid)) continue;
			suspect.process.command = procTable::commandLine(pid);
			if(suspect.process.command.empty()) continue;
			if(pattern.isGiven() && pattern.matchedBy(pid, suspect.process.command).empty()) continue;
			suspect.folder = procTable::folderOf(pid);
			if(tiesTo(suspect, *asked.folder)) orphans.push_back(suspect);
		}
		return orphans;
	}

	std::string orphanLine(const orphan& found, std::size_t clip) {
		return "! pid " + std::to_string(found.process.pid) + " was orphaned (its parent is now PID 1) but ties "
			"to this session: started "
			+ duration::age(wallClock::now() - found.process.started) + " ago, after the session began, in "
				+ found.folder.value_or("?") + ": "
			+ utf8Text::clipped(found.process.command, clip) + "\n";
	}
}

int processTreeReport::ofPid(long long rootPid, processView& view) {
	const Tree tree = treeUnder(processSnapshot(), rootPid);
	if(tree.empty()) return processSubject::reportMissing(rootPid);
	const std::string pid = std::to_string(rootPid);
	return printTree(tree, view, procTable::counted(tree.size()) + " in the tree of pid " + pid,
		"no process in the tree of pid " + pid + " matches the pattern");
}

int processTreeReport::ofSession(processView& view) {
	const long long rootPid = callSession::rootPid();
	const Tree tree = treeUnder(processSnapshot(), rootPid);
	if(tree.empty()) return processSubject::reportMissing(rootPid);
	const std::string pid = std::to_string(rootPid);
	return printTree(tree, view,
		"pid " + pid + " is this session's top process; " + procTable::counted(tree.size()) + " in its tree",
		"no process in this session's tree (pid " + pid + ") matches the pattern; tree=true without pid looks only at the"
			" processes this session started: without tree, the pattern is tried on every process");
}

int sessionProcessesReport::print(processView& view) {
	const long long rootPid = callSession::rootPid();
	const std::optional<runningProcess> root = procTable::withoutCommand(rootPid);
	if(!root) return processSubject::reportMissing(rootPid);
	const session asked = {*root, procTable::folderOf(rootPid), procTable::ownLine()};
	const processSnapshot snapshot;
	ListedProcesses started = startedBy(asked, snapshot, view.pattern);
	const std::size_t exited = std::erase_if(started,
		[](const listedProcess& listed) { return procTable::hasExited(listed.process); });
	std::string exitedWords;
	if(exited > 0) exitedWords = "; " + std::to_string(exited) + " more exited and not yet collected by the parent";
	const std::vector<orphan> orphans = orphansOf(asked, snapshot, view.pattern);
	const std::string opening = "this session (pid " + std::to_string(rootPid);
	if(started.empty() && orphans.empty()) {
		return ftReport::noResult(opening + ") has no matching process still running" + exitedWords
			+ view.pattern.uncheckedClause());
	}
	std::string verdict = opening + ", in " + asked.folder.value_or("?") + ") has " + procTable::counted(started.size())
		+ " still running";
	if(!orphans.empty()) {
		verdict += ", and " + quantity::of(orphans.size(), "orphan", "orphans")
			+ " it most likely left";
	}
	ftReport::verdict(verdict + exitedWords);
	if(!started.empty()) processRows::print(started, view);
	for(const orphan& found : orphans) ftReport::row(orphanLine(found, view.clip), processRows::record(found.process));
	view.pattern.noteUnchecked();
	return FT_OK;
}
