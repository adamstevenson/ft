#include "procTable.h"

#include "commandPattern.h"
#include "fail.h"
#include "files.h"
#include "numbers.h"
#include "regex.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <csignal>
#include <pwd.h>
#include <unistd.h>
#include <unordered_set>

namespace {
	// Places in the fields of /proc/<pid>/stat after the command name: field N of the file is at N - 3.
	constexpr std::size_t STATE_FIELD = 0;
	constexpr std::size_t PARENT_FIELD = 1;
	constexpr std::size_t SESSION_FIELD = 3;
	constexpr std::size_t CPU_USER_FIELD = 11;
	constexpr std::size_t CPU_SYSTEM_FIELD = 12;
	constexpr std::size_t THREADS_FIELD = 17;
	constexpr std::size_t START_FIELD = 19;
	constexpr std::size_t RESIDENT_PAGES_FIELD = 21;

	long long systemSetting(int name, long long usual) {
		const long long value = ::sysconf(name);
		if(value < 1) return usual;
		return value;
	}

	// The unit of the times in /proc/<pid>/stat.
	long long ticksPerSecond() {
		static const long long ticks = systemSetting(_SC_CLK_TCK, 100);
		return ticks;
	}

	// The unit of the resident size there: 4 KB on most machines, 16 or 64 KB on some ARM ones.
	long long pageBytes() {
		static const long long bytes = systemSetting(_SC_PAGESIZE, 4096);
		return bytes;
	}

	double bootTime() {
		static const double booted = static_cast<double>(wallClock::now())
			- text::toReal(files::read("/proc/uptime").value_or(""));
		return booted;
	}

	Processes matchingBeside(commandPattern& pattern, const Pids& leftOut) {
		Processes processes;
		for(const long long pid : procTable::pids()) {
			if(holdsPid(leftOut, pid)) continue;
			std::string command = procTable::commandLine(pid);
			if(command.empty() || !pattern.matches(command)) continue;
			std::optional<runningProcess> process = procTable::withoutCommand(pid);
			if(!process) continue;
			process->command = std::move(command);
			processes.push_back(std::move(*process));
		}
		return processes;
	}
}

bool holdsPid(const Pids& pids, long long pid) {
	return std::find(pids.begin(), pids.end(), pid) != pids.end();
}

bool shareAPid(const Pids& some, const Pids& others) {
	return std::any_of(some.begin(), some.end(), [&](long long pid) { return holdsPid(others, pid); });
}

bool procTable::isHere() {
	return files::isFolder("/proc/self");
}

void procTable::requireProc(const std::string& command) {
	if(!isHere()) fail("ft " + command + " reads /proc, which this system does not have");
}

Pids procTable::pids() {
	Pids pids;
	for(const std::string& name : files::names("/proc").value_or(Strings())) {
		if(text::isDigits(name)) pids.push_back(text::toInteger(name));
	}
	return pids;
}

Processes procTable::everyone() {
	Processes processes;
	for(const long long pid : pids()) {
		const std::optional<runningProcess> process = withoutCommand(pid);
		if(process) processes.push_back(*process);
	}
	return processes;
}

Processes procTable::withCommands() {
	commandPattern any;
	return matchingBeside(any, {});
}

Processes procTable::matchingOthers(commandPattern& pattern) {
	return matchingBeside(pattern, ownLine());
}

std::optional<runningProcess> procTable::byPid(long long pid) {
	std::optional<runningProcess> process = withoutCommand(pid);
	if(!process || processOfThread(pid) != 0) return std::nullopt;
	process->command = commandOrName(pid);
	return process;
}

long long procTable::processOfThread(long long id) {
	const long long pid = text::toInteger(status(id).get("Tgid"));
	if(pid == id) return 0;
	return pid;
}

std::optional<runningProcess> procTable::withoutCommand(long long pid) {
	const std::string stat = content(pid, "stat").value_or("");
	// The command name before the fields can itself hold spaces and parentheses.
	const std::size_t close = stat.rfind(')');
	if(close == text::npos) return std::nullopt;
	const Strings fields = text::split(" ", text::trim(std::string_view(stat).substr(close + 1)));
	if(fields.size() <= RESIDENT_PAGES_FIELD) return std::nullopt;
	runningProcess process;
	process.pid = pid;
	process.state = fields[STATE_FIELD];
	process.parent = text::toInteger(fields[PARENT_FIELD]);
	process.session = text::toInteger(fields[SESSION_FIELD]);
	process.startTicks = text::toInteger(fields[START_FIELD]);
	process.started = static_cast<long long>(numbers::rounded(bootTime()
		+ static_cast<double>(process.startTicks) / static_cast<double>(ticksPerSecond())));
	process.cpuSeconds = (text::toInteger(fields[CPU_USER_FIELD])
		+ text::toInteger(fields[CPU_SYSTEM_FIELD])) / ticksPerSecond();
	process.residentBytes = text::toInteger(fields[RESIDENT_PAGES_FIELD]) * pageBytes();
	process.threads = text::toInteger(fields[THREADS_FIELD]);
	return process;
}

bool procTable::hasExited(const runningProcess& process) {
	return process.state == "Z" && process.threads <= 1;
}

bool procTable::stillRuns(const runningProcess& process) {
	const std::optional<runningProcess> now = withoutCommand(process.pid);
	return now && !hasExited(*now) && now->startTicks == process.startTicks;
}

Pids procTable::ownLine() {
	Pids own;
	long long pid = ::getpid();
	while(pid > 1 && !holdsPid(own, pid)) {
		own.push_back(pid);
		pid = parentOf(pid);
	}
	return own;
}

long long procTable::parentOf(long long pid) {
	const std::optional<runningProcess> process = withoutCommand(pid);
	if(!process) return 0;
	return process->parent;
}

std::unordered_map<long long, Pids> procTable::childrenByParent() {
	std::unordered_map<long long, Pids> children;
	for(const runningProcess& process : everyone()) children[process.parent].push_back(process.pid);
	return children;
}

Pids procTable::treeOf(long long root) {
	return treesOf({root});
}

Pids procTable::treesOf(const Pids& roots) {
	const std::unordered_map<long long, Pids> children = childrenByParent();
	Pids trees = roots;
	std::unordered_set<long long> held(roots.begin(), roots.end());
	for(std::size_t at = 0; at < trees.size(); at++) {
		const auto below = children.find(trees[at]);
		if(below == children.end()) continue;
		for(const long long child : below->second) {
			if(held.insert(child).second) trees.push_back(child);
		}
	}
	return trees;
}

// The process comes first, so it has its signal before it can notice that a child it waits for has ended.
void procTable::signalTree(pid_t root, int signal) {
	for(const long long pid : treeOf(root)) {
		::kill(static_cast<pid_t>(pid), signal);
		signal = SIGKILL;
	}
}

void procTable::stopTree(pid_t root) {
	signalTree(root, SIGKILL);
}

bool procTable::isBeneath(long long pid, long long ancestor) {
	long long parent = parentOf(pid);
	while(parent > 0 && parent != ancestor) parent = parentOf(parent);
	return parent == ancestor;
}

std::string procTable::commandLine(long long pid) {
	std::string line = content(pid, "cmdline").value_or("");
	std::replace_if(line.begin(), line.end(),
		[](char byte) { return byte == '\0' || byte == '\t' || byte == '\n' || byte == '\r'; }, ' ');
	return text::trim(line);
}

std::string procTable::commandOrName(long long pid) {
	const std::string command = commandLine(pid);
	if(!command.empty()) return command;
	return "[" + text::trim(content(pid, "comm").value_or("")) + "]";
}

Strings procTable::arguments(long long pid) {
	const std::string line = content(pid, "cmdline").value_or("");
	if(line.empty()) return {};
	const std::string_view separator("\0", 1);
	return text::split(separator, text::trimRight(line, separator));
}

orderedMap<std::string, std::string> procTable::status(long long pid) {
	static const std::string KILOBYTES = "~^(\\d+) kB$~";
	orderedMap<std::string, std::string> fields;
	for(const std::string& line : text::split("\n", content(pid, "status").value_or(""))) {
		const std::size_t colon = line.find(':');
		if(colon == text::npos) continue;
		std::string value = text::trim(std::string_view(line).substr(colon + 1));
		if(regex::matches(KILOBYTES, value)) value = std::to_string(text::toInteger(value) * 1024);
		fields[line.substr(0, colon)] = value;
	}
	return fields;
}

std::optional<std::string> procTable::content(long long pid, const std::string& name) {
	return files::read(pathOf(pid, name));
}

std::optional<std::vector<long long>> procTable::descriptors(long long pid) {
	const std::optional<Strings> names = files::names(pathOf(pid, "fd"));
	if(!names) return std::nullopt;
	std::vector<long long> numbers;
	for(const std::string& name : *names) numbers.push_back(text::toInteger(name));
	std::sort(numbers.begin(), numbers.end());
	return numbers;
}

std::string procTable::pathOf(long long pid, const std::string& name) {
	return "/proc/" + std::to_string(pid) + "/" + name;
}

std::string procTable::descriptorLink(long long pid, long long descriptor) {
	return pathOf(pid, "fd/" + std::to_string(descriptor));
}

std::optional<std::string> procTable::folderOf(long long pid) {
	return files::linkTarget(pathOf(pid, "cwd"));
}

std::string procTable::workingFolder(long long pid) {
	return folderOf(pid).value_or("?");
}

std::optional<long long> procTable::uidOf(long long pid) {
	const std::optional<struct stat> folder = files::status(pathOf(pid, ""));
	if(!folder) return std::nullopt;
	return folder->st_uid;
}

std::string procTable::ownerOf(long long pid) {
	const std::optional<long long> uid = uidOf(pid);
	if(!uid) return "?";
	return userName(*uid);
}

bool procTable::isOwn(long long pid) {
	const std::optional<long long> uid = uidOf(pid);
	return uid && *uid == static_cast<long long>(::geteuid());
}

std::string procTable::unreadableReason(long long pid) {
	if(isOwn(pid)) return "it runs as you but is protected (not dumpable), so only root may read it";
	return "it runs as " + ownerOf(pid);
}

std::optional<std::string> procTable::accountOf(long long uid) {
	const struct passwd* account = ::getpwuid(static_cast<uid_t>(uid));
	if(account == nullptr) return std::nullopt;
	return account->pw_name;
}

std::string procTable::userName(long long uid) {
	return accountOf(uid).value_or("uid " + std::to_string(uid));
}

std::string procTable::shownCommand(long long pid) {
	return utf8Text::middleClipped(commandLine(pid), CLIP);
}

std::string procTable::named(const Processes& processes, std::size_t shown) {
	Strings names;
	for(const runningProcess& process : processes) {
		if(names.size() == shown) break;
		names.push_back("pid " + std::to_string(process.pid) + " " + utf8Text::middleClipped(process.command, CLIP));
	}
	if(processes.size() > shown) names.push_back(std::to_string(processes.size() - shown) + " more");
	return text::join("; ", names);
}

std::string procTable::counted(std::size_t count) {
	return quantity::of(count, "process", "processes");
}
