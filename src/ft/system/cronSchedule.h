#pragma once
#include "dayClock.h"
#include "text.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

// One cron schedule: five fields (minute, hour, day of month, month, weekday) or an @nickname. A day matches as
// cron decides it: when both the day and the weekday field are restricted (neither starts with *), either may
// match; otherwise both must. Where the clocks change, a schedule whose minute or hour starts with * runs whenever the
// clock shows its time, twice in the hour that is repeated. Any other runs once: the first time in that hour, and at
// the change itself when its own time is skipped.
class cronSchedule {
public:
	explicit cronSchedule(const std::string& text);

	// Why cron would skip this schedule, or '' when it reads.
	const std::string& problem() const { return trouble; }
	bool isAtBoot() const { return atBoot; }
	// "every 5 minutes", "at 03:30 on the 13th or on Friday".
	std::string words() const;
	// The first run after an epoch second, read on the zone's clock; nothing for an @reboot entry and for a schedule
	// no date satisfies (the 30th of February).
	std::optional<long long> runAfter(long long now, const std::string& zone) const;

private:
	static constexpr std::size_t FIELDS = 5;

	bool atBoot = false;
	std::string trouble;
	Strings fields;
	// What each field allows, lowest first.
	std::array<std::vector<int>, FIELDS> values;

	bool isRestricted(std::size_t field) const { return fields[field][0] != '*'; }
	bool runsOn(int month, int day, int weekday) const;
	std::optional<long long> runOnDay(const dayClock& clock, long long now) const;
	std::string timeWords() const;
	std::string dayWords() const;
};
