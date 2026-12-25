// What a process in a sandbox can and cannot reach: files, other processes, sockets and a few calls of the kernel.
#include "fail.h"
#include "files.h"
#include "process.h"
#include "sandboxChecks.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/ioctl.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#endif

using sandboxChecks::tries;

namespace {
	const std::vector<int> DENIED = {EACCES};
	const std::vector<int> NOT_PERMITTED = {EPERM};

	std::function<long()> opening(const std::string& path, int flags) {
		return [path, flags]() { return static_cast<long>(::open(path.c_str(), flags | O_CLOEXEC, 0600)); };
	}

	std::function<long()> running(const std::string& program) {
		return [program]() -> long {
			if(process::run({.command = {program}}).exit == 0) return 0;
			errno = EACCES;
			return -1;
		};
	}

	void ownFolders(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		test.write("home/project/tool", "#!/bin/sh\necho ran > ran\n", 0755);
		tries inside(test, {.folder = project});
		inside.add("a new file in the project", opening(project + "/new", O_WRONLY | O_CREAT));
		inside.add("a path from the project on", opening("tool", O_RDONLY));
		inside.add("a program of the project", running(project + "/tool"));
		inside.add("a program of the system", running("true"));
		inside.add("a new file in the temporary folder",
			[]() { return opening(process::environmentValue("TMPDIR") + "/new", O_WRONLY | O_CREAT)(); });
		inside.add("a move between folders of the project", [&]() {
			if(!files::makeFolder(project + "/below")) return -1;
			return ::rename("new", "below/new");
		});
		inside.add("/dev/null", opening("/dev/null", O_WRONLY | O_TRUNC));
		inside.add("its own maps", opening("/proc/self/maps", O_RDONLY));
		inside.run();
		for(const char* name : {"a new file in the project", "a path from the project on", "a program of the project",
			"a program of the system", "a new file in the temporary folder", "a move between folders of the project",
			"/dev/null", "its own maps"}) {
			inside.allowed(name);
		}
		test.check("the move is there afterwards", files::isFile(project + "/below/new"));
	}

	void outsideFiles(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		const std::string secret = test.pathOf("home/secret");
		test.write("home/project/own", "own");
		test.makeLink(secret, "home/project/link");
		tries inside(test, {.folder = project});
		inside.add("reading the home folder's files", opening(secret, O_RDONLY));
		inside.add("reading them through a link in the project", opening("link", O_RDONLY));
		inside.add("listing the home folder", opening(test.pathOf("home"), O_RDONLY | O_DIRECTORY));
		inside.add("a new file in the home folder", opening(test.pathOf("home/new"), O_WRONLY | O_CREAT));
		inside.add("a new file in the shared temporary folder",
			opening(files::temporaryFolder() + "/new", O_WRONLY | O_CREAT));
		inside.add("emptying a file", [&]() { return ::truncate(secret.c_str(), 0); });
		inside.add("removing a file", [&]() { return ::unlink(secret.c_str()); });
		inside.add("moving a file out", [&]() { return ::rename("own", test.pathOf("home/own").c_str()); });
		inside.add("a second name for a file outside", [&]() { return ::link(secret.c_str(), "taken"); });
		inside.add("the terminal", opening("/dev/tty", O_RDWR));
		inside.run();
		for(const char* name : {"reading the home folder's files", "reading them through a link in the project",
			"listing the home folder", "a new file in the home folder", "a new file in the shared temporary folder",
			"emptying a file", "removing a file", "moving a file out"}) {
			inside.refused(name, DENIED);
		}
		inside.refused("a second name for a file outside", {EXDEV, EACCES});
		inside.refused("the terminal", {EACCES, ENXIO});
		test.same("the file outside is as it was", test.read("home/secret"), "a secret\n");
	}

	void furtherFolders(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		test.write("read/file", "x");
		test.write("written/file", "x");
		tries inside(test,
			{.folder = project, .readable = {test.pathOf("read")}, .writable = {test.pathOf("written")}});
		inside.add("reading a folder let in to be read", opening(test.pathOf("read/file"), O_RDONLY));
		inside.add("writing one let in to be read", opening(test.pathOf("read/file"), O_WRONLY));
		inside.add("writing a folder let in to be written", opening(test.pathOf("written/new"), O_WRONLY | O_CREAT));
		inside.run();
		inside.allowed("reading a folder let in to be read");
		inside.refused("writing one let in to be read", DENIED);
		inside.allowed("writing a folder let in to be written");
	}

	void refusedFolders(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		sandboxChecks::makeProject(test);
		for(const std::string& folder : Strings{"/", test.pathOf("home"), test.folder(), test.pathOf("missing")}) {
			startedProgram inside([&]() {
				return sandbox::supervise([&](const std::string& temporaryFolder) {
					sandbox::confine({.folder = folder}, temporaryFolder);
					return FT_OK;
				});
			}, {.keepsErrors = true});
			test.same("no sandbox is made for " + folder, inside.ending().exit, FT_ERROR);
			test.check("and it is said why", text::contains(inside.errors(), folder), inside.errors());
		}
	}

	void openedBefore(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		const int secret = ::open(test.pathOf("home/secret").c_str(), O_RDONLY);
		tries inside(test, {.folder = project});
		inside.add("a file opened before", [=]() { return ::fcntl(secret, F_GETFD); });
		inside.run();
		inside.refused("a file opened before", {EBADF});
		::close(secret);
	}

#ifdef __linux__
	void otherProcesses(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		const startedProgram outside = startedProgram::sleeper({"outside"});
		const std::string itsFolder = "/proc/" + outside.pidText();
		tries inside(test, {.folder = project});
		inside.add("the environment of a process outside", opening(itsFolder + "/environ", O_RDONLY));
		inside.add("the memory of a process outside", opening(itsFolder + "/mem", O_RDONLY));
		inside.add("tracing a process outside",
			[&]() { return ::ptrace(PTRACE_ATTACH, outside.pid(), nullptr, nullptr); });
		inside.add("a signal to a process outside", [&]() { return ::kill(outside.pid(), SIGTERM); });
		inside.add("a signal to itself", []() { return ::kill(::getpid(), 0); });
		inside.add("the limits of a process outside", [&]() {
			const struct rlimit none = {0, 0};
			return ::prlimit(outside.pid(), RLIMIT_CPU, &none, nullptr);
		});
		inside.add("its own limits", []() {
			const struct rlimit few = {64, 64};
			return ::setrlimit(RLIMIT_NOFILE, &few);
		});
		inside.run();
		inside.refused("the environment of a process outside", DENIED);
		inside.refused("the memory of a process outside", DENIED);
		inside.refused("tracing a process outside", NOT_PERMITTED);
		if(sandbox::gaps().empty()) inside.refused("a signal to a process outside", NOT_PERMITTED);
		inside.refused("the limits of a process outside", NOT_PERMITTED);
		inside.allowed("a signal to itself");
		inside.allowed("its own limits");
	}

	std::function<long()> socketOf(int family, int type) {
		return [=]() { return ::socket(family, type, 0); };
	}

	std::function<long()> pairOf(int type) {
		return [=]() {
			int ends[2];
			return ::socketpair(AF_UNIX, type | SOCK_CLOEXEC, 0, ends);
		};
	}

	void sockets(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		for(const bool hasNetwork : {false, true}) {
			tries inside(test, {.folder = project, .hasNetwork = hasNetwork});
			inside.add("TCP", socketOf(AF_INET, SOCK_STREAM));
			inside.add("UDP over IPv6", socketOf(AF_INET6, SOCK_DGRAM));
			inside.add("a Unix socket", socketOf(AF_UNIX, SOCK_STREAM));
			inside.add("a pair of streams", pairOf(SOCK_STREAM));
			inside.add("a pair of packet sockets", pairOf(SOCK_SEQPACKET));
			inside.add("a pair of datagram sockets", pairOf(SOCK_DGRAM));
			inside.add("a pair of raw sockets", pairOf(SOCK_RAW));
			inside.run();
			for(const char* name : {"TCP", "UDP over IPv6"}) {
				if(hasNetwork) {
					inside.allowed(name);
				} else {
					inside.refused(name, DENIED);
				}
			}
			for(const char* name : {"a Unix socket", "a pair of datagram sockets", "a pair of raw sockets"}) {
				inside.refused(name, DENIED);
			}
			inside.allowed("a pair of streams");
			inside.allowed("a pair of packet sockets");
		}
	}

	struct sockaddr_un addressOf(const std::string& path) {
		struct sockaddr_un address = {};
		address.sun_family = AF_UNIX;
		path.copy(address.sun_path, sizeof(address.sun_path) - 1);
		return address;
	}

	// A socket of the test's own, outside, that waits at the path.
	int listeningAt(const std::string& path, int type) {
		const int listening = ::socket(AF_UNIX, type | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
		const struct sockaddr_un address = addressOf(path);
		if(::bind(listening, reinterpret_cast<const struct sockaddr*>(&address), sizeof(address)) != 0) return -1;
		if(type != SOCK_DGRAM && ::listen(listening, 1) != 0) return -1;
		return listening;
	}

	// The end of a pair, made to reach the socket at the path in each of the ways there are.
	std::function<long()> pairReaching(const std::string& path, int type) {
		return [=]() -> long {
			int ends[2];
			if(::socketpair(AF_UNIX, type | SOCK_CLOEXEC, 0, ends) != 0) return -1;
			const struct sockaddr_un address = addressOf(path);
			const struct sockaddr* const target = reinterpret_cast<const struct sockaddr*>(&address);
			::sendto(ends[0], "out", 3, MSG_NOSIGNAL, target, sizeof(address));
			const int whilePaired = ::connect(ends[0], target, sizeof(address));
			::close(ends[1]);
			if(whilePaired == 0) return 0;
			return ::connect(ends[0], target, sizeof(address));
		};
	}

	void pairsStayInside(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		tries inside(test, {.folder = project});
		std::map<std::string, int> listening;
		for(const auto& [name, type] : std::map<std::string, int>{
				{"stream", SOCK_STREAM}, {"packet", SOCK_SEQPACKET}, {"datagram", SOCK_DGRAM}}) {
			// Short and from the current folder, as the path of a socket holds 107 bytes.
			listening[name] = listeningAt(name, type);
			test.check("a " + name + " socket waits outside", listening[name] >= 0);
			inside.add(name, pairReaching("../../" + name, type));
		}
		inside.run();
		for(const auto& [name, socket] : listening) {
			inside.refused(name, {EACCES, EISCONN, EINVAL});
			char taken = 0;
			test.check("nothing arrives at the " + name + " socket",
				::recv(socket, &taken, 1, 0) < 0 && ::accept(socket, nullptr, nullptr) < 0);
			::close(socket);
		}
	}

	void kernelCalls(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		constexpr long IO_URING_SETUP = 425;
		constexpr long FIRST_X32_CALL = 0x40000000;
		tries inside(test, {.folder = project});
		inside.add("io_uring", []() { return ::syscall(IO_URING_SETUP, 1, nullptr); });
		inside.add("the user's keys", []() { return ::syscall(SYS_keyctl, 0, -3, 0); });
		inside.add("shared memory by number", []() { return ::syscall(SYS_shmget, 0, 4096, 0600); });
		inside.add("typing into a terminal", []() { return ::ioctl(STDIN_FILENO, TIOCSTI, "x"); });
		inside.add("typing into it with bits the kernel drops",
			[]() { return ::syscall(SYS_ioctl, STDIN_FILENO, TIOCSTI | (1UL << 32), "x"); });
#ifdef __x86_64__
		inside.add("an x32 call", []() { return ::syscall(FIRST_X32_CALL + SYS_getpid); });
#endif
		inside.run();
		inside.refused("io_uring", {ENOSYS});
		for(const char* name : {"the user's keys", "shared memory by number", "typing into a terminal",
			"typing into it with bits the kernel drops"}) {
			inside.refused(name, NOT_PERMITTED);
		}
#ifdef __x86_64__
		inside.refused("an x32 call", {ENOSYS});
#endif
	}

#ifdef __x86_64__
	// getpid by the way of a 32-bit program, whose calls have other numbers.
	int callAs32Bit() {
		int answer = 0;
		asm volatile("int $0x80" : "=a"(answer) : "a"(20) : "memory");
		return answer;
	}

	void otherProcessors(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		startedProgram inside([&]() {
			return sandbox::supervise([&](const std::string& temporaryFolder) {
				sandbox::confine({.folder = project}, temporaryFolder);
				const struct rlimit noCore = {0, 0};
				if(::setrlimit(RLIMIT_CORE, &noCore) != 0) return FT_ERROR;
				return callAs32Bit();
			});
		});
		test.same("a program that makes 32-bit calls is ended", inside.ending().exit, 128 + SIGSYS);
	}

	const testGroup OTHER_PROCESSORS("sandbox", {{"32-bit calls", otherProcessors}});
#endif

	const testGroup LINUX_ONLY("sandbox", {{"other processes", otherProcesses}, {"sockets", sockets},
		{"pairs of sockets reach nothing outside", pairsStayInside}, {"calls of the kernel", kernelCalls}});
#endif

	const testGroup GROUP("sandbox", {{"its own folders", ownFolders}, {"files outside", outsideFiles},
		{"further folders", furtherFolders}, {"folders it refuses", refusedFolders},
		{"files opened before", openedBefore}});
}
