#include "processContext.h"

#include "procTable.h"
#include "shownPath.h"
#include "wallClock.h"
#include "wording.h"

std::string processContext::of(long long pid, long long started) {
	const std::string uptime = "up " + duration::age(wallClock::now() - started);
	const std::optional<std::string> folder = procTable::folderOf(pid);
	if(!folder) return uptime;
	return uptime + " in " + shownPath::of(*folder);
}
