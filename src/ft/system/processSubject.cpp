#include "processSubject.h"

#include "callSession.h"
#include "ftReport.h"
#include "wording.h"

namespace {
	constexpr std::size_t NAME_CLIP = 60;
}

std::optional<runningProcess> processSubject::chosen(const flagValues& flags) {
	if(flags.has("--pid")) return procTable::byPid(askedPid(flags));
	return procTable::byPid(callSession::rootPid());
}

long long processSubject::askedPid(const flagValues& flags) {
	return positiveNumber::from(flags.text("--pid"), "--pid", procTable::HIGHEST_PID);
}

std::string processSubject::named(const runningProcess& process, const flagValues& flags) {
	if(flags.has("--pid")) return of(process);
	return of(process) + ", this session's top process";
}

std::string processSubject::of(const runningProcess& process) {
	return "pid " + std::to_string(process.pid) + " (" + utf8Text::clipped(process.command, NAME_CLIP) + ")";
}

std::string processSubject::missing(long long pid) {
	const std::string named = "pid " + std::to_string(pid);
	const long long owner = procTable::processOfThread(pid);
	if(owner == 0) return "no process with " + named;
	return named + " is no process but a thread of pid " + std::to_string(owner);
}

std::string processSubject::noneMatch(const std::string& rawPattern) {
	return "no process matches '" + rawPattern + "'";
}

int processSubject::reportMissing(long long pid) {
	return ftReport::noResult(missing(pid));
}
