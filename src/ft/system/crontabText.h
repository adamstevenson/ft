#pragma once
#include <string>

// A file cron reads, told by its name or its lines, so a read of it can point at ft_cron. Measured: 13 reads of
// ops/crontab worked a next run out by hand, ANDed the day fields cron ORs, and were wrong.
class crontabText {
public:
	// Whether the path is named or placed as a system crontab, which names a user on each line: /etc/crontab and
	// the files of /etc/cron.d.
	static bool isSystemPlace(const std::string& path);
	// Whether the path is a crontab: in a system crontab's place, or holding a CRON_TZ or SHELL line and a cron
	// entry.
	static bool holds(const std::string& path);
	// The note after a read of a crontab; nothing for any other file.
	static void writeNote(const std::string& path);
};
