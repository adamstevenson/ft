#include "timeReading.h"

#include "dateText.h"
#include "fail.h"
#include "regex.h"
#include "text.h"
#include "wallClock.h"

namespace {
	const std::string EXAMPLES = "1733670000, 2026-12-08 15:42:05, 2026-12-08T15:42:05Z, tomorrow 9am, -3 days";
	const std::string EPOCH_SECONDS = "~^@?\\d{10}$|^@\\d{1,17}$~";
	const std::string EPOCH_MILLISECONDS = "~^\\d{13}$~";
	const std::string UNIT_EPOCH = "~^@?(\\d+)\\s*(s|ms|us|ns)(?:\\s+(?:UTC|GMT|Z))?$~i";

	// The digits of an epoch of this era in seconds, which open the same epoch in a smaller unit.
	constexpr std::size_t SECONDS_DIGITS = 10;

	// An epoch written with its unit: the digits an epoch of this era has in that unit. Measured: 1795988833482ms was
	// read as that many milliseconds from now, a date in 2083.
	struct epochUnit {
		const char* suffix;
		std::size_t digits;
		const char* name;
	};

	constexpr epochUnit EPOCH_UNITS[] = {
		{"s", SECONDS_DIGITS, "seconds"},
		{"ms", SECONDS_DIGITS + 3, "milliseconds"},
		{"us", SECONDS_DIGITS + 6, "microseconds"},
		{"ns", SECONDS_DIGITS + 9, "nanoseconds"},
	};
}

timeReading::reading timeReading::of(const std::string& given, const std::string& assumedZone, long long now) {
	const std::string text = text::trim(given);
	if(regex::matches(EPOCH_SECONDS, text)) return ofEpoch(text::toInteger(text::trimLeft(text, "@")), text, "seconds");
	if(regex::matches(EPOCH_MILLISECONDS, text)) return ofEpoch(text::toInteger(text) / 1000, text, "milliseconds");
	const std::optional<reading> epoch = unitEpoch(text);
	if(epoch) return *epoch;
	return ofWords(text, assumedZone, now);
}

// 1795988833482ms, 1795988833s: an epoch in the unit it names, when its digits are an epoch's in that unit;
// nothing for anything else, so 1500ms stays a span from now.
std::optional<timeReading::reading> timeReading::unitEpoch(const std::string& text) {
	const std::optional<regex::match> found = regex::first(UNIT_EPOCH, text);
	if(!found) return std::nullopt;
	const std::string& number = (*found)[1];
	const std::string suffix = text::lower((*found)[2]);
	for(const epochUnit& unit : EPOCH_UNITS) {
		if(suffix == unit.suffix && number.size() == unit.digits) {
			return ofEpoch(text::toInteger(number.substr(0, SECONDS_DIGITS)), text, unit.name);
		}
	}
	return std::nullopt;
}

timeReading::reading timeReading::ofEpoch(long long seconds, const std::string& text, const std::string& unit) {
	return {seconds, {"Read " + text + " as epoch " + unit + "."}, ""};
}

// A time that carries its own zone is read as written. One that names none is read in the assumed zone, and a
// relative phrase from the same now the report measures from, so "-3 days" is exactly 3d ago. A date such as
// 2026-02-30 is refused, since it would otherwise roll over into March without a word.
timeReading::reading timeReading::ofWords(const std::string& text, const std::string& assumedZone, long long now) {
	const dateText::check check = dateText::checked(text);
	if(check.stoppedAt) refuse(text, *check.stoppedAt);
	if(!check.warnings.empty()) {
		fail("could not read '" + text + "' as a time: " + text::join("; ", check.warnings)
			+ "; forms that work: " + EXAMPLES);
	}
	reading read;
	read.epoch = *dateText::epochOf(text, now, assumedZone);
	if(!check.namesZone) {
		read.assumed = assumedZone;
		read.notes.push_back("Read '" + text + "' as " + assumedZone
			+ ", since it names no zone (in_zone sets another).");
	}
	const std::optional<long long> repeated = dateText::repeatedAt(text, read.epoch, assumedZone);
	if(repeated) {
		read.notes.push_back("The clocks go back then, so they show that time twice. This is the first; the second is "
			+ wallClock::format("x-m-d\\TH:i:s\\Z", *repeated, "UTC") + ", epoch " + std::to_string(*repeated) + ".");
	}
	return read;
}

// The part of the text the reader stopped at, when that is not the whole of it.
void timeReading::refuse(const std::string& text, std::size_t stoppedAt) {
	std::string where;
	if(stoppedAt > 0) where = " from '" + text.substr(stoppedAt) + "' on";
	fail("could not read '" + text + "' as a time" + where + "; forms that work: " + EXAMPLES);
}
