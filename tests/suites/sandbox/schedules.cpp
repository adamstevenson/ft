// How the system schedules programs: one in a sandbox may change that for itself, and for nothing outside.
#include "sandboxChecks.h"

#ifdef __linux__
#include <cerrno>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

using sandboxChecks::tries;

namespace {
	constexpr int NICEST = 19;
	// As linux/ioprio.h has them: a kind of id, and the class idle.
	constexpr int IO_PROCESS = 1;
	constexpr int IO_USER = 3;
	constexpr int IO_IDLE = 3 << 13;

	void ofOthers(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		const startedProgram outside = startedProgram::sleeper({"outside"});
		const pid_t other = outside.pid();
		const struct sched_param none = {};
		tries inside(test, {.folder = project});
		inside.add("the priority of a process outside", [&]() { return ::setpriority(PRIO_PROCESS, other, NICEST); });
		// A user and a group without processes stand for one's own, which would be slowed down if this were allowed.
		inside.add("that of all processes of a user", []() { return ::setpriority(PRIO_USER, 4000000000U, NICEST); });
		inside.add("that of a group", []() { return ::setpriority(PRIO_PGRP, 2000000000, NICEST); });
		inside.add("the disk priority of a process outside",
			[&]() { return ::syscall(SYS_ioprio_set, IO_PROCESS, other, IO_IDLE); });
		inside.add("that of all of a user", []() { return ::syscall(SYS_ioprio_set, IO_USER, 4000000000U, IO_IDLE); });
		inside.add("the scheduler of a process outside",
			[&]() { return ::sched_setscheduler(other, SCHED_BATCH, &none); });
		inside.add("its parameters", [&]() { return ::sched_setparam(other, &none); });
		inside.add("its own priority", []() { return ::setpriority(PRIO_PROCESS, 0, NICEST); });
		inside.add("its own disk priority", []() { return ::syscall(SYS_ioprio_set, IO_PROCESS, 0, IO_IDLE); });
		inside.add("its own scheduler", [&]() { return ::sched_setscheduler(0, SCHED_BATCH, &none); });
		inside.run();
		for(const char* name : {"the priority of a process outside", "that of all processes of a user", "that of a group",
			"the disk priority of a process outside", "that of all of a user",
			"the scheduler of a process outside", "its parameters"}) {
			inside.refused(name, {EPERM});
		}
		for(const char* name : {"its own priority", "its own disk priority", "its own scheduler"}) inside.allowed(name);
		test.same("the process outside is as it was",
			::getpriority(PRIO_PROCESS, other), ::getpriority(PRIO_PROCESS, 0));
		test.same("in its scheduler too", ::sched_getscheduler(other), ::sched_getscheduler(0));
	}

	const testGroup GROUP("sandbox", {{"schedules of programs outside", ofOthers}});
}
#endif
