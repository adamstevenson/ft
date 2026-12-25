#include "dayClock.h"

#include "wallClock.h"

#include <limits>

namespace {
	constexpr long long DAY_SECONDS = 86400;
	constexpr long long MINUTE_SECONDS = 60;

	// The first second between two at which the zone no longer has the offset it has at the earlier one.
	long long changeBetween(long long earlier, long long later, const std::string& zone) {
		const int offset = wallClock::at(earlier, zone).offset;
		while(later - earlier > 1) {
			const long long middle = earlier + (later - earlier) / 2;
			if(wallClock::at(middle, zone).offset == offset) {
				earlier = middle;
			} else {
				later = middle;
			}
		}
		return later;
	}
}

// No zone is a whole day off UTC, so the day of its clock lies within these three days of UTC.
dayClock::dayClock(long long day, const std::string& zone)
	: utcMidnight(day * DAY_SECONDS), offsetBefore(wallClock::at(utcMidnight - DAY_SECONDS, zone).offset),
		offsetAfter(wallClock::at(utcMidnight + 2 * DAY_SECONDS, zone).offset),
		changedAt(std::numeric_limits<long long>::max()) {
	if(offsetBefore == offsetAfter) return;
	changedAt = changeBetween(utcMidnight - DAY_SECONDS, utcMidnight + 2 * DAY_SECONDS, zone);
}

std::optional<long long> dayClock::shownBeforeChange(int minute) const {
	const long long moment = utcMidnight + minute * MINUTE_SECONDS - offsetBefore;
	if(moment >= changedAt) return std::nullopt;
	return moment;
}

std::optional<long long> dayClock::shownFromChange(int minute) const {
	const long long moment = utcMidnight + minute * MINUTE_SECONDS - offsetAfter;
	if(moment < changedAt) return std::nullopt;
	return moment;
}
