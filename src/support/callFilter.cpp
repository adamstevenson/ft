#include "callFilter.h"

#include "fail.h"

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

namespace {
#ifdef __x86_64__
	constexpr std::uint32_t PROCESSOR = AUDIT_ARCH_X86_64;
#else
	constexpr std::uint32_t PROCESSOR = AUDIT_ARCH_AARCH64;
#endif
	// The numbers of the x32 calls, a second way to every call of x86_64, begin here.
	constexpr std::uint32_t FIRST_X32_CALL = 0x40000000;

	// Not in the headers of older systems, and the same on both processors.
	constexpr std::uint32_t IO_URING_SETUP = 425;
	constexpr std::uint32_t IO_URING_ENTER = 426;
	constexpr std::uint32_t IO_URING_REGISTER = 427;

	struct refusedCall {
		std::uint32_t number;
		int problem;
	};

	constexpr std::array REFUSED = {
		// It opens sockets without the call for one. Programs do without it when the kernel does not have it.
		refusedCall{IO_URING_SETUP, ENOSYS}, refusedCall{IO_URING_ENTER, ENOSYS},
		refusedCall{IO_URING_REGISTER, ENOSYS},
		refusedCall{SYS_add_key, EPERM}, refusedCall{SYS_request_key, EPERM}, refusedCall{SYS_keyctl, EPERM},
		// Each reaches what a program outside made, by a number that anybody can guess or a name.
		refusedCall{SYS_shmget, EPERM}, refusedCall{SYS_shmat, EPERM}, refusedCall{SYS_shmctl, EPERM},
		refusedCall{SYS_semget, EPERM}, refusedCall{SYS_semop, EPERM}, refusedCall{SYS_semtimedop, EPERM},
		refusedCall{SYS_semctl, EPERM}, refusedCall{SYS_msgget, EPERM}, refusedCall{SYS_msgsnd, EPERM},
		refusedCall{SYS_msgrcv, EPERM}, refusedCall{SYS_msgctl, EPERM}, refusedCall{SYS_mq_open, EPERM},
		refusedCall{SYS_mq_unlink, EPERM},
	};

	// sched_setaffinity is not among them, as programs that pin their threads name each by its number.
	constexpr std::array<std::uint32_t, 4> OF_ONE_PROCESS = {SYS_prlimit64, SYS_sched_setscheduler, SYS_sched_setparam,
		SYS_sched_setattr};
	// What ioprio_set calls a process, which no header of the C library names.
	constexpr std::uint32_t IOPRIO_PROCESS = 1;

	constexpr std::array NETWORK_FAMILIES = {AF_INET, AF_INET6, AF_NETLINK};
	// The kinds of pair whose ends reach each other only. The end of a pair of datagram sockets can still send to any
	// Unix socket by its path.
	constexpr std::array CLOSED_PAIRS = {SOCK_STREAM, SOCK_SEQPACKET};
	// The bits of a socket's type that are no flags.
	constexpr std::uint32_t TYPE_BITS = 0xf;
	// Both put text into a terminal as if the user had typed it.
	constexpr std::array TYPING_REQUESTS = {TIOCSTI, TIOCLINUX};

	constexpr std::uint32_t refusal(int problem) {
		return SECCOMP_RET_ERRNO | static_cast<std::uint32_t>(problem);
	}

	// The filter as the kernel runs it, from the first instruction to the first that returns.
	class filterProgram {
	public:
		void load(std::size_t offset) {
			add(BPF_LD | BPF_W | BPF_ABS, static_cast<std::uint32_t>(offset));
		}

		// The low half of an argument, which is all that the kernel reads of the ones looked at here.
		void loadArgument(std::size_t index) {
			load(offsetof(struct seccomp_data, args) + index * sizeof(std::uint64_t));
		}

		void keepBits(std::uint32_t bits) {
			add(BPF_ALU | BPF_AND | BPF_K, bits);
		}

		void answer(std::uint32_t action) {
			add(BPF_RET | BPF_K, action);
		}

		void answerWhenEqual(std::uint32_t value, std::uint32_t action) {
			add(BPF_JMP | BPF_JEQ | BPF_K, value, 0, 1);
			answer(action);
		}

		void answerUnlessEqual(std::uint32_t value, std::uint32_t action) {
			add(BPF_JMP | BPF_JEQ | BPF_K, value, 1, 0);
			answer(action);
		}

		void answerFrom(std::uint32_t value, std::uint32_t action) {
			add(BPF_JMP | BPF_JGE | BPF_K, value, 0, 1);
			answer(action);
		}

		// The rules apply to this one call, and have to answer it whatever its arguments are.
		void forCall(std::uint32_t number, const filterProgram& rules) {
			add(BPF_JMP | BPF_JEQ | BPF_K, number, 0, static_cast<std::uint8_t>(rules.instructions.size()));
			instructions.insert(instructions.end(), rules.instructions.begin(), rules.instructions.end());
		}

		void raise() {
			const struct sock_fprog program = {static_cast<unsigned short>(instructions.size()), instructions.data()};
			if(::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0) return;
			fail(std::string("the sandbox cannot filter calls: ") + std::strerror(errno));
		}

	private:
		std::vector<struct sock_filter> instructions;

		void add(int code, std::uint32_t value, std::uint8_t whenTrue = 0, std::uint8_t whenFalse = 0) {
			instructions.push_back({static_cast<std::uint16_t>(code), whenTrue, whenFalse, value});
		}
	};

	filterProgram socketRules(bool hasNetwork) {
		filterProgram rules;
		rules.loadArgument(0);
		if(hasNetwork) {
			for(const int family : NETWORK_FAMILIES) {
				rules.answerWhenEqual(static_cast<std::uint32_t>(family), SECCOMP_RET_ALLOW);
			}
		}
		rules.answer(refusal(EACCES));
		return rules;
	}

	filterProgram pairRules() {
		filterProgram rules;
		rules.loadArgument(1);
		rules.keepBits(TYPE_BITS);
		for(const int type : CLOSED_PAIRS) {
			rules.answerWhenEqual(static_cast<std::uint32_t>(type), SECCOMP_RET_ALLOW);
		}
		rules.answer(refusal(EACCES));
		return rules;
	}

	filterProgram terminalRules() {
		filterProgram rules;
		rules.loadArgument(1);
		for(const int request : TYPING_REQUESTS) {
			rules.answerWhenEqual(static_cast<std::uint32_t>(request), refusal(EPERM));
		}
		rules.answer(SECCOMP_RET_ALLOW);
		return rules;
	}

	// For the calls whose first argument is a process. One may change its own limits and schedule, asked for as
	// process 0. Limits set for another could end it, and a schedule set for it would outlast the sandbox.
	filterProgram ownProcessRules() {
		filterProgram rules;
		rules.loadArgument(0);
		rules.answerUnlessEqual(0, refusal(EPERM));
		rules.answer(SECCOMP_RET_ALLOW);
		return rules;
	}

	// The same for the calls that say first what kind of id follows. With 0 as the id of a group or a user they would
	// reach programs outside.
	filterProgram ownPriorityRules(std::uint32_t processKind) {
		filterProgram rules;
		rules.loadArgument(0);
		rules.answerUnlessEqual(processKind, refusal(EPERM));
		rules.loadArgument(1);
		rules.answerUnlessEqual(0, refusal(EPERM));
		rules.answer(SECCOMP_RET_ALLOW);
		return rules;
	}
}

std::string callFilter::missing() {
	const std::uint32_t action = SECCOMP_RET_KILL_PROCESS;
	if(::syscall(SYS_seccomp, SECCOMP_GET_ACTION_AVAIL, 0, &action) == 0) return "";
	return std::string("this kernel cannot filter calls (seccomp): ") + std::strerror(errno);
}

void callFilter::raise(bool hasNetwork) {
	filterProgram filter;
	filter.load(offsetof(struct seccomp_data, arch));
	// A 32-bit program has other numbers for its calls, so none of the rules would hold for it.
	filter.answerUnlessEqual(PROCESSOR, SECCOMP_RET_KILL_PROCESS);
	filter.load(offsetof(struct seccomp_data, nr));
#ifdef __x86_64__
	filter.answerFrom(FIRST_X32_CALL, refusal(ENOSYS));
#endif
	for(const refusedCall& call : REFUSED) filter.answerWhenEqual(call.number, refusal(call.problem));
	filter.forCall(SYS_socket, socketRules(hasNetwork));
	filter.forCall(SYS_socketpair, pairRules());
	filter.forCall(SYS_ioctl, terminalRules());
	for(const std::uint32_t call : OF_ONE_PROCESS) filter.forCall(call, ownProcessRules());
	filter.forCall(SYS_setpriority, ownPriorityRules(PRIO_PROCESS));
	filter.forCall(SYS_ioprio_set, ownPriorityRules(IOPRIO_PROCESS));
	filter.answer(SECCOMP_RET_ALLOW);
	filter.raise();
}

#else

std::string callFilter::missing() {
	return "the sandbox filters calls on Linux for x86_64 and arm64 only";
}

void callFilter::raise(bool) {
	fail(missing());
}

#endif
