#pragma once
#include "processRows.h"

// ft ps tree=true: a process and everything under it, one line each, indented two spaces a level. ft's own call
// chain is marked rather than left out, since the processes it started hang beneath it.
class processTreeReport {
public:
	// The exit code.
	static int ofPid(long long rootPid, processView& view);
	static int ofSession(processView& view);
};

// ft ps mine=true: what this session started that still runs, which is everything beneath its top process less this
// call's own line. A process whose parent exited is reparented to PID 1 and leaves that tree; one started after the
// session began whose command line or folder names the session's folder is most likely the session's own, a server
// left behind, so it is flagged.
class sessionProcessesReport {
public:
	// The exit code.
	static int print(processView& view);
};
