#include "fileWalls.h"

#include "fail.h"

#ifdef __linux__

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

// The kernel's own header is missing or too old on many systems whose kernel has all of this, so what is needed of
// linux/landlock.h is written here. The numbers of the calls are the same on every processor the sandbox runs on.
namespace {
	constexpr long CREATE_RULES = 444;
	constexpr long ADD_RULE = 445;
	constexpr long RESTRICT_SELF = 446;
	constexpr unsigned ASK_VERSION = 1;
	constexpr int RULE_FOR_PATH = 1;

	constexpr std::uint64_t EXECUTE = 1ULL << 0;
	constexpr std::uint64_t WRITE_FILE = 1ULL << 1;
	constexpr std::uint64_t READ_FILE = 1ULL << 2;
	constexpr std::uint64_t READ_FOLDER = 1ULL << 3;
	constexpr std::uint64_t REMOVE_FOLDER = 1ULL << 4;
	constexpr std::uint64_t REMOVE_FILE = 1ULL << 5;
	constexpr std::uint64_t MAKE_FOLDER = 1ULL << 7;
	constexpr std::uint64_t MAKE_FILE = 1ULL << 8;
	constexpr std::uint64_t MAKE_SOCKET = 1ULL << 9;
	constexpr std::uint64_t MAKE_PIPE = 1ULL << 10;
	constexpr std::uint64_t MAKE_LINK = 1ULL << 12;
	constexpr std::uint64_t MOVE_BETWEEN_FOLDERS = 1ULL << 13;
	constexpr std::uint64_t TRUNCATE = 1ULL << 14;
	constexpr std::uint64_t CONTROL_DEVICE = 1ULL << 15;

	constexpr std::uint64_t READING = EXECUTE | READ_FILE | READ_FOLDER;
	constexpr std::uint64_t WRITING = READING | WRITE_FILE | REMOVE_FOLDER | REMOVE_FILE | MAKE_FOLDER | MAKE_FILE
		| MAKE_SOCKET | MAKE_PIPE | MAKE_LINK | MOVE_BETWEEN_FOLDERS | TRUNCATE | CONTROL_DEVICE;
	// Those that mean something for a path that is no folder; the kernel refuses a rule with others for one.
	constexpr std::uint64_t OF_ONE_FILE = EXECUTE | READ_FILE | WRITE_FILE | TRUNCATE | CONTROL_DEVICE;

	constexpr std::uint64_t ABSTRACT_SOCKETS = 1ULL << 0;
	constexpr std::uint64_t SIGNALS = 1ULL << 1;

	// The first that holds back the truncation of a file: without it a file outside could be emptied.
	constexpr int NEEDED_VERSION = 3;
	constexpr int DEVICES_VERSION = 5;
	constexpr int SIGNALS_VERSION = 6;

	struct handledRights {
		std::uint64_t files;
		std::uint64_t network;
		std::uint64_t scopes;
	};

	struct __attribute__((packed)) pathRule {
		std::uint64_t allowed;
		std::int32_t place;
	};

	// Below 0 with the reason in errno where there is none.
	int kernelVersion() {
		return static_cast<int>(::syscall(CREATE_RULES, nullptr, 0, ASK_VERSION));
	}

	// All that this version knows, so that whatever no rule allows is refused.
	std::uint64_t knownRights() {
		if(kernelVersion() >= DEVICES_VERSION) return (CONTROL_DEVICE << 1) - 1;
		return (TRUNCATE << 1) - 1;
	}

	std::string systemProblem() {
		return std::strerror(errno);
	}
}

std::string fileWalls::missing() {
	const int version = kernelVersion();
	if(version >= NEEDED_VERSION) return "";
	if(version >= 0) {
		return "this kernel's Landlock has version " + std::to_string(version) + ", and the sandbox needs version "
			+ std::to_string(NEEDED_VERSION) + ", which came with Linux 6.2";
	}
	if(errno == EOPNOTSUPP) return "this kernel has Landlock but it is turned off (its boot option lsm= leaves it out)";
	if(errno == ENOSYS) return "this kernel has no Landlock; the sandbox needs Linux 6.2 or newer";
	return "Landlock cannot be used here: " + systemProblem();
}

bool fileWalls::holdSignals() {
	return kernelVersion() >= SIGNALS_VERSION;
}

fileWalls::fileWalls() {
	handledRights handled = {knownRights(), 0, 0};
	std::size_t size = sizeof(handled);
	if(holdSignals()) {
		handled.scopes = ABSTRACT_SOCKETS | SIGNALS;
	} else {
		size = offsetof(handledRights, network);
	}
	rules = static_cast<int>(::syscall(CREATE_RULES, &handled, size, 0));
	if(rules < 0) fail("the sandbox cannot be made: " + systemProblem());
}

fileWalls::~fileWalls() {
	::close(rules);
}

void fileWalls::allowReading(const std::string& path) const {
	allow(path, READING);
}

void fileWalls::allowWriting(const std::string& path) const {
	allow(path, WRITING);
}

void fileWalls::allowDevice(const std::string& path) const {
	allow(path, READ_FILE | WRITE_FILE | TRUNCATE | CONTROL_DEVICE);
}

void fileWalls::allow(const std::string& path, std::uint64_t rights) const {
	const int place = ::open(path.c_str(), O_PATH | O_CLOEXEC);
	if(place < 0) fail("the sandbox cannot open " + path + ": " + systemProblem());
	struct stat found = {};
	if(::fstat(place, &found) != 0 || !S_ISDIR(found.st_mode)) rights &= OF_ONE_FILE;
	const pathRule rule = {rights & knownRights(), place};
	const long answer = ::syscall(ADD_RULE, rules, RULE_FOR_PATH, &rule, 0);
	const std::string problem = systemProblem();
	::close(place);
	if(answer != 0) fail("the sandbox cannot let " + path + " in: " + problem);
}

void fileWalls::raise() const {
	if(::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) fail("no_new_privs cannot be set: " + systemProblem());
	if(::syscall(RESTRICT_SELF, rules, 0) == 0) return;
	if(errno == E2BIG) fail("the sandbox cannot be made: it would be inside too many others");
	fail("the sandbox cannot be made: " + systemProblem());
}

#else

std::string fileWalls::missing() {
	return "the sandbox is made of parts of the Linux kernel, and this is another system";
}

bool fileWalls::holdSignals() {
	return false;
}

fileWalls::fileWalls() {
	fail(missing());
}

fileWalls::~fileWalls() = default;
void fileWalls::allowReading(const std::string&) const {}
void fileWalls::allowWriting(const std::string&) const {}
void fileWalls::allowDevice(const std::string&) const {}
void fileWalls::allow(const std::string&, std::uint64_t) const {}
void fileWalls::raise() const {}

#endif
