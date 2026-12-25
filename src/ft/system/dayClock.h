#pragma once
#include <optional>
#include <string>

// What a zone's clock shows on one day of the calendar. When daylight time begins or ends it skips an hour or shows
// one twice.
class dayClock {
public:
	// The day is counted from 1970-01-01.
	dayClock(long long day, const std::string& zone);

	// The epoch second at which it shows a minute of the day before its change, or on a day without one.
	std::optional<long long> shownBeforeChange(int minute) const;
	// The one at which it shows that minute from its change on.
	std::optional<long long> shownFromChange(int minute) const;
	// The epoch second at which the clock is changed. It has a meaning only for a minute the clock skips.
	long long change() const { return changedAt; }

private:
	long long utcMidnight;
	// Seconds east of UTC, before and from the change.
	int offsetBefore;
	int offsetAfter;
	long long changedAt;
};
