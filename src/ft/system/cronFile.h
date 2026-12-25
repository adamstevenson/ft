#pragma once
#include "cronSchedule.h"

#include <optional>
#include <string>
#include <vector>

struct cronEntry {
	// The schedule as written.
	std::string timing;
	std::string user;
	std::string command;
	// '' for what is neither a name in the tz database nor a rule as TZ takes it.
	std::string zone;
	cronSchedule schedule;
	// Why cron skips the line, or ''.
	std::string problem;
	// Where it stands: a path, or stdin.
	std::string source;
	std::size_t line = 0;
	// The epoch second of its next run; nothing for @reboot, a schedule that never runs, or a line cron cannot read.
	std::optional<long long> next;
};

using CronEntries = std::vector<cronEntry>;

struct crontab {
	// A path, or stdin.
	std::string source;
	// Whose it is, '' for a system crontab, which names the user on each line.
	std::string owner;
	Strings lines;
};

// The entries of one crontab. CRON_TZ sets the zone of the entries after it; without one above them, TZ does.
class cronFile {
public:
	// The next runs are counted from an epoch second.
	static CronEntries entriesOf(const crontab& given, std::string zone, long long now);
	// Whether a crontab names a user after each schedule, as /etc/crontab does: every entry has a field after its
	// schedule and a command after that, and that field is an account on this machine, or, in a system crontab's
	// place or when one name heads every entry, a user name that is no program on PATH. A crontab copied off another
	// host names users this machine does not have.
	static bool hasUserField(const crontab& given);
};
