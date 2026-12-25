#include "callSession.h"

#include "files.h"
#include "procTable.h"

#include <unistd.h>

namespace {
	// Claude Code runs as a binary named claude, or as node running its cli. Its helper processes rewrite their
	// title into one argument ("claude bg-spare --bg-spare …"), so the first word is what counts.
	bool isClaude(long long pid) {
		Strings arguments = procTable::arguments(pid);
		if(arguments.size() > 2) arguments.resize(2);
		for(const std::string& argument : arguments) {
			const std::string firstWord = text::split(" ", text::trimLeft(argument, " "), 2)[0];
			if(files::nameOf(firstWord) == "claude" || text::contains(argument, "claude-code")) return true;
		}
		return false;
	}
}

long long callSession::rootPid() {
	Pids ancestors = procTable::ownLine();
	if(!ancestors.empty()) ancestors.erase(ancestors.begin());
	for(const long long pid : ancestors) {
		if(isClaude(pid)) return pid;
	}
	const std::optional<runningProcess> caller = procTable::withoutCommand(::getppid());
	if(!caller) return ::getppid();
	if(caller->session > 1 && holdsPid(ancestors, caller->session)) return caller->session;
	if(caller->parent > 1) return caller->parent;
	return caller->pid;
}
