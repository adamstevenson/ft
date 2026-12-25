#include "cronSchedule.h"

#include "orderedMap.h"
#include "regex.h"
#include "wallClock.h"

#include <algorithm>
#include <set>

namespace {
	enum field : std::size_t { MINUTE, HOUR, DAY, MONTH, WEEKDAY };

	struct span {
		long long low;
		long long high;
	};

	constexpr std::array<span, 5> BOUNDS = {{{0, 59}, {0, 23}, {1, 31}, {1, 12}, {0, 7}}};
	const orderedMap<std::string, std::string> NICKNAMES = {{"@yearly", "0 0 1 1 *"}, {"@annually", "0 0 1 1 *"},
		{"@monthly", "0 0 1 * *"}, {"@weekly", "0 0 * * 0"}, {"@daily", "0 0 * * *"}, {"@midnight", "0 0 * * *"},
		{"@hourly", "0 * * * *"}};
	const std::string AT_BOOT = "@reboot";
	const Strings MONTHS = {"January", "February", "March", "April", "May", "June", "July", "August",
		"September", "October", "November", "December"};
	const Strings WEEKDAYS = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
	const std::string FIELD_PART = "~^(\\*|(\\w+)(?:-(\\w+))?)(?:/(\\d+))?$~";
	const std::string STEPS_ONLY = "~^\\*/(\\d+)$~";
	const std::string SPACES = "~\\s+~";
	// Up to this many run times a day are spelled out as clock times.
	constexpr std::size_t CLOCK_TIMES = 4;
	// Every weekday and date combination recurs within 40 years, the 29th of February having the longest wait; a
	// schedule with no run by then never runs.
	constexpr long long SEARCH_DAYS = 14610;
	constexpr long long DAY_SECONDS = 86400;

	// Why a text that is not five fields is no schedule.
	std::string noScheduleIn(const std::string& text) {
		const std::string lower = text::lower(text);
		if(lower == AT_BOOT || NICKNAMES.has(lower)) {
			return "'" + text + "' is no nickname to cron, which takes " + lower + " in lower case only";
		}
		return "'" + text + "' is neither five fields nor an @nickname";
	}

	// The place in its list of a name such as jan or fri, the only form cron reads; -1 for none.
	long long placeNamed(const std::string& word, const Strings& names) {
		const auto isNamedSo = [&](const std::string& name) { return text::lower(name.substr(0, 3)) == word; };
		const auto found = std::find_if(names.begin(), names.end(), isNamedSo);
		if(found == names.end()) return -1;
		return found - names.begin();
	}

	// A number, or a month or weekday name; below every bound for anything else.
	long long numberOf(const std::string& word, std::size_t field) {
		if(text::isDigits(word)) return text::toInteger(word);
		if(field == WEEKDAY) return placeNamed(word, WEEKDAYS);
		if(field != MONTH) return -1;
		return placeNamed(word, MONTHS) + 1;
	}

	// * is the whole field, 5 is 5 to 5, 1-5 is 1 to 5, and 5/15 is 5 to the end of the field.
	span spanOf(const regex::match& part, std::size_t field) {
		if(part[1] == "*") return BOUNDS[field];
		const long long from = numberOf(part[2], field);
		if(!part[3].empty()) return {from, numberOf(part[3], field)};
		if(!part[4].empty()) return {from, BOUNDS[field].high};
		return {from, from};
	}

	// The values a field allows, lowest first; empty when cron could not read it.
	std::vector<int> expanded(const std::string& written, std::size_t field) {
		std::set<int> values;
		for(const std::string& part : text::split(",", text::lower(written))) {
			const std::optional<regex::match> found = regex::first(FIELD_PART, part);
			if(!found) return {};
			const span range = spanOf(*found, field);
			long long step = 1;
			if(!(*found)[4].empty()) step = text::toInteger((*found)[4]);
			if(step < 1 || range.low < BOUNDS[field].low || range.high > BOUNDS[field].high || range.low > range.high) return {};
			step = std::min(step, range.high + 1);
			for(long long value = range.low; value <= range.high; value += step) values.insert(static_cast<int>(value));
		}
		return std::vector<int>(values.begin(), values.end());
	}

	bool allows(const std::vector<int>& values, int value) {
		return std::binary_search(values.begin(), values.end(), value);
	}

	// The N of a field written */N whose values lie N apart all around, else 0: cron starts each hour and day anew, so
	// */45 runs at :00 and :45.
	long long evenStepOf(const std::string& written, std::size_t field) {
		const std::optional<regex::match> found = regex::first(STEPS_ONLY, written);
		if(!found) return 0;
		const long long step = text::toInteger((*found)[1]);
		if((BOUNDS[field].high + 1) % step != 0) return 0;
		return step;
	}

	// "0, 5, 10"
	std::string numberList(const std::vector<int>& values) {
		Strings texts;
		for(const int value : values) texts.push_back(std::to_string(value));
		return text::join(", ", texts);
	}

	// ":00, :30"
	std::string minuteList(const std::vector<int>& minutes) {
		Strings texts;
		for(const int minute : minutes) texts.push_back(text::format(":%02d", minute));
		return text::join(", ", texts);
	}

	// "03:30, 15:30"
	std::string clockTimes(const std::vector<int>& hours, const std::vector<int>& minutes) {
		Strings texts;
		for(const int hour : hours) {
			for(const int minute : minutes) texts.push_back(text::format("%02d:%02d", hour, minute));
		}
		return text::join(", ", texts);
	}

	// "1st, 15th", "13th", "22nd".
	std::string ordinals(const std::vector<int>& days) {
		Strings texts;
		for(const int day : days) {
			const bool isTeen = day / 10 == 1;
			std::string suffix = "th";
			if(!isTeen && day % 10 == 1) suffix = "st";
			if(!isTeen && day % 10 == 2) suffix = "nd";
			if(!isTeen && day % 10 == 3) suffix = "rd";
			texts.push_back(std::to_string(day) + suffix);
		}
		return text::join(", ", texts);
	}

	// "Monday to Friday" for a run of three or more, else "Monday, Wednesday". The first name is that of the value first.
	std::string spanOrList(const std::vector<int>& values, const Strings& names, int first) {
		const auto nameOf = [&](int value) { return names[static_cast<std::size_t>(value - first)]; };
		const bool isRun = values.size() >= 3 && values.back() - values.front() == static_cast<int>(values.size()) - 1;
		if(isRun) return nameOf(values.front()) + " to " + nameOf(values.back());
		Strings named;
		for(const int value : values) named.push_back(nameOf(value));
		return text::join(", ", named);
	}
}

cronSchedule::cronSchedule(const std::string& text) {
	if(text == AT_BOOT) {
		atBoot = true;
		return;
	}
	fields = regex::split(SPACES, NICKNAMES.get(text, text));
	if(fields.size() != FIELDS) {
		trouble = noScheduleIn(text);
		return;
	}
	for(std::size_t field = 0; field < FIELDS; field++) {
		values[field] = expanded(fields[field], field);
		if(values[field].empty()) {
			trouble = "cannot read the field '" + fields[field] + "'";
			return;
		}
	}
	std::vector<int>& weekdays = values[WEEKDAY];
	if(weekdays.back() != 7) return;
	weekdays.pop_back();
	if(!allows(weekdays, 0)) weekdays.insert(weekdays.begin(), 0);
}

std::string cronSchedule::words() const {
	if(atBoot) return "at boot";
	const std::string time = timeWords();
	const std::string days = dayWords();
	if(days.empty() && text::startsWith(time, "at ")) return time + " every day";
	return text::trim(time + " " + days);
}

std::optional<long long> cronSchedule::runAfter(long long now, const std::string& zone) const {
	if(atBoot) return std::nullopt;
	const wallClock::moment today = wallClock::at(now, zone);
	const long long firstDay = wallClock::daysBefore(today.year, today.month, today.day);
	for(long long offset = 0; offset < SEARCH_DAYS; offset++) {
		const wallClock::moment day = wallClock::at((firstDay + offset) * DAY_SECONDS, "UTC");
		if(!runsOn(day.month, day.day, day.weekday)) continue;
		const std::optional<long long> run = runOnDay(dayClock(firstDay + offset, zone), now);
		if(run) return run;
	}
	return std::nullopt;
}

// The first run of the day after an epoch second.
std::optional<long long> cronSchedule::runOnDay(const dayClock& clock, long long now) const {
	const bool followsClock = !isRestricted(MINUTE) || !isRestricted(HOUR);
	std::optional<long long> soonest;
	const auto consider = [&](long long run) {
		if(run > now && (!soonest || run < *soonest)) soonest = run;
	};
	for(const int hour : values[HOUR]) {
		for(const int minute : values[MINUTE]) {
			const std::optional<long long> before = clock.shownBeforeChange(hour * 60 + minute);
			const std::optional<long long> after = clock.shownFromChange(hour * 60 + minute);
			if(before) consider(*before);
			if(after && (followsClock || !before)) consider(*after);
			if(!before && !after && !followsClock) consider(clock.change());
		}
	}
	return soonest;
}

bool cronSchedule::runsOn(int month, int day, int weekday) const {
	if(!allows(values[MONTH], month)) return false;
	const bool onDay = allows(values[DAY], day);
	const bool onWeekday = allows(values[WEEKDAY], weekday);
	if(isRestricted(DAY) && isRestricted(WEEKDAY)) return onDay || onWeekday;
	return onDay && onWeekday;
}

std::string cronSchedule::timeWords() const {
	const std::vector<int>& minutes = values[MINUTE];
	const std::vector<int>& hours = values[HOUR];
	const bool everyHour = hours.size() == 24;
	const bool everyMinute = minutes.size() == 60;
	const long long minuteStep = evenStepOf(fields[MINUTE], MINUTE);
	const long long hourStep = evenStepOf(fields[HOUR], HOUR);
	if(everyHour && everyMinute) return "every minute";
	if(everyHour && minuteStep > 0) return "every " + std::to_string(minuteStep) + " minutes";
	if(everyHour) return "every hour at " + minuteList(minutes);
	if(everyMinute) return "every minute of hour " + numberList(hours);
	if(minutes.size() * hours.size() <= CLOCK_TIMES) return "at " + clockTimes(hours, minutes);
	if(hourStep > 0) return "every " + std::to_string(hourStep) + " hours at " + minuteList(minutes);
	std::string hourWords = fields[HOUR];
	if(regex::matches(STEPS_ONLY, hourWords)) hourWords = numberList(hours);
	return "at minute " + fields[MINUTE] + " of hour " + hourWords;
}

// "on the 13th or on Friday": cron runs a line whose day of the month and day of the week are both restricted on a day
// that matches EITHER, so the words say or; one restricted alone must match.
std::string cronSchedule::dayWords() const {
	const bool isAnyDate = values[DAY].size() == 31;
	const bool isAnyWeekday = values[WEEKDAY].size() == 7;
	const bool isEither = isRestricted(DAY) && isRestricted(WEEKDAY);
	const bool isEveryDay = isEither && (isAnyDate || isAnyWeekday);
	Strings parts;
	if(!isAnyDate && !isEveryDay) parts.push_back("on the " + ordinals(values[DAY]));
	if(!isAnyWeekday && !isEveryDay) parts.push_back("on " + spanOrList(values[WEEKDAY], WEEKDAYS, 0));
	std::string joint = " and ";
	if(isEither) joint = " or ";
	const std::string days = text::join(joint, parts);
	if(values[MONTH].size() == 12) return days;
	return text::trim(days + " in " + spanOrList(values[MONTH], MONTHS, 1));
}
