#pragma once
#include "text.h"

#include <string>

// The running processes a listed folder belongs to: their working folder lies in it, or their command line
// names it. A listing shows files only, and a task about a folder can be about what runs from it as much as what
// lies in it (measured: two runs asked about the services started with --home naming their folder listed it, read
// every file, and never looked at a process). This session's own processes, the agent and its tools, are left out.
class folderProcesses {
public:
	// "2 running processes, outside this session, work in or name work: pid 41 in spool/stuck: … --role resize --home
	// /tmp/w/work, pid 42 in spool/ok: … --role notify ...; ft_env pid=41 shows the environment of one", or '' when
	// none does or the system has no /proc. Each gives its working folder and the words of its command line the others
	// do not share, since a run told only that ft_ps shows them picked the stuck worker's role by guess, twice.
	static std::string note(const Strings& folders);
	// Whether a command line names the folder, or a path in it, as a whole path: neither /mnt/srv/app nor /srv/app-old
	// names /srv/app, while -I/srv/app, --home=/srv/app/data and file:///srv/app do.
	static bool isNamedIn(const std::string& command, const std::string& folder);
};
