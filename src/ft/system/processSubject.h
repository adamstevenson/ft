#pragma once
#include "argParser.h"
#include "procTable.h"

#include <optional>
#include <string>

// The process ft limits, env and mem report on: pid=N, or by default this session's top process, whose
// environment and limits every command the session runs inherits.
class processSubject {
public:
	// Nothing when no process has the pid asked for, which missing() then explains.
	static std::optional<runningProcess> chosen(const flagValues& flags);
	static long long askedPid(const flagValues& flags);
	// "pid 1234 (php -S …)", plus ", this session's top process" when no pid was named.
	static std::string named(const runningProcess& process, const flagValues& flags);
	static std::string of(const runningProcess& process);
	// "no process with pid 12", or "pid 12 is no process but a thread of pid 10".
	static std::string missing(long long pid);
	// "no process matches 'server.php'"
	static std::string noneMatch(const std::string& rawPattern);
	// The exit code of an answer that found nothing.
	static int reportMissing(long long pid);
};
