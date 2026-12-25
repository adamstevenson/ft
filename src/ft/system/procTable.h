#pragma once
#include "orderedMap.h"
#include "text.h"

#include <optional>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <unordered_map>
#include <vector>

class commandPattern;

using Pids = std::vector<long long>;

bool holdsPid(const Pids& pids, long long pid);
bool shareAPid(const Pids& some, const Pids& others);

// One process as /proc told of it at one moment.
struct runningProcess {
	long long pid = 0;
	long long parent = 0;
	long long session = 0;
	// The arguments joined by spaces, on one line.
	std::string command;
	std::string state;
	// Clock ticks from the boot to its start, which tell it from a later process given the same pid.
	long long startTicks = 0;
	// The epoch second it started.
	long long started = 0;
	long long cpuSeconds = 0;
	long long residentBytes = 0;
	long long threads = 0;
};

using Processes = std::vector<runningProcess>;

// The process table, read from /proc so it works where ps, pgrep and kill are not installed. Every command
// sees processes through it.
class procTable {
public:
	// The width a report cuts a command line to: enough to tell two servers apart.
	static constexpr std::size_t CLIP = 120;
	// Linux never hands out a pid above 2^22, the most pid_max can be set to.
	static constexpr long long HIGHEST_PID = 4194304;

	static bool isHere();
	static void requireProc(const std::string& command);

	// In the order of their digits as text: 1, 10, 100, 2.
	static Pids pids();
	// Every process less its command, in that order, from one read each.
	static Processes everyone();
	// Every process that has a command line, which a kernel thread has not.
	static Processes withCommands();
	// Those whose command line matches the pattern, less this process and its ancestors, whose own command lines carry
	// it.
	static Processes matchingOthers(commandPattern& pattern);
	// Nothing when no process has that pid, and for the id of a thread. A kernel thread is named [its name], as ps shows
	// it.
	static std::optional<runningProcess> byPid(long long pid);
	// The process less its command, which takes a second read.
	static std::optional<runningProcess> withoutCommand(long long pid);
	// The pid of the process a thread belongs to when the number is the id of a thread, which /proc opens like a pid
	// though it does not list it; 0 for a pid and for a number that names neither.
	static long long processOfThread(long long id);
	// Whether it has ended and is listed only until its parent asks how. A process whose main thread alone has ended
	// shows the same state, but runs on in its other threads.
	static bool hasExited(const runningProcess& process);
	// Whether a process found earlier still runs: it has not exited, and its pid does not name another by now.
	static bool stillRuns(const runningProcess& process);

	// This process and every ancestor below init, itself first.
	static Pids ownLine();
	// 0 when the process has gone.
	static long long parentOf(long long pid);
	static std::unordered_map<long long, Pids> childrenByParent();
	// The process first, then every process under it. Listed before any is killed, since a killed parent's
	// children move to init.
	static Pids treeOf(long long root);
	// The same for several, each process once.
	static Pids treesOf(const Pids& roots);
	// Sends the process the signal, and every process under it a SIGKILL.
	static void signalTree(pid_t root, int signal);
	// KILLs the process and every process under it.
	static void stopTree(pid_t root);
	// Whether the ancestor started the process, or started what did.
	static bool isBeneath(long long pid, long long ancestor);

	// '' for a kernel thread and a process that has gone.
	static std::string commandLine(long long pid);
	// The command line, or a kernel thread's [name].
	static std::string commandOrName(long long pid);
	static Strings arguments(long long pid);
	// /proc/<pid>/status by field name, its kB sizes in bytes; empty when the process has gone.
	static orderedMap<std::string, std::string> status(long long pid);
	// The content of /proc/<pid>/<name>; nothing when it cannot be read, the reason in files::lastProblem().
	static std::optional<std::string> content(long long pid, const std::string& name);
	// The numbers of its open descriptors, lowest first; nothing when this user may not read them.
	static std::optional<std::vector<long long>> descriptors(long long pid);
	// "/proc/12/fd".
	static std::string pathOf(long long pid, const std::string& name);
	// The link in /proc to what a descriptor holds open.
	static std::string descriptorLink(long long pid, long long descriptor);
	// The folder it works in; nothing when this user may not read it.
	static std::optional<std::string> folderOf(long long pid);
	// The same as printed, '?' when it is not known.
	static std::string workingFolder(long long pid);

	// The user a process runs as: nothing, or '?', when the process has gone.
	static std::optional<long long> uidOf(long long pid);
	static std::string ownerOf(long long pid);
	// Whether it runs as the user ft runs as.
	static bool isOwn(long long pid);
	// Why this user may not read what /proc has of it: "it runs as root".
	static std::string unreadableReason(long long pid);
	// The name of a user's account; nothing when the system knows no such user.
	static std::optional<std::string> accountOf(long long uid);
	// The same as printed, "uid 1005" when it is not known.
	static std::string userName(long long uid);

	// A pid's command line cut to CLIP in the middle: the program stays at the head, and the arguments that tell two
	// workers apart, the script, its flags and files, stay at the tail.
	static std::string shownCommand(long long pid);
	// "pid 12 php worker.php; pid 15 php worker.php; 3 more".
	static std::string named(const Processes& processes, std::size_t shown);
	// "1 process", "3 processes".
	static std::string counted(std::size_t count);
};
