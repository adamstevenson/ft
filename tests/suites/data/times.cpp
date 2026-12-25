// Times that ft time once read wrong, and the ages that find, ls and du take.
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <cstdlib>

namespace {
	constexpr long long HOUR = 3600;
	constexpr long long DAY = 86400;

	programAnswer timeAt(const testCase& test, const std::string& given) {
		return test.ft({"time", "--at", given});
	}

	// The epoch second in an answer of ft time, 0 for none.
	long long epochOf(const testCase& test, const std::string& given) {
		const auto found = regex::first(R"(~epoch (-?\d+)~)", timeAt(test, given).all());
		if(!found) return 0;
		return text::toInteger((*found)[1]);
	}

	void checkCounted(testCase& test, const std::string& label, const std::string& given, long long secondsFromNow) {
		constexpr long long MOST_SECONDS_LATE = 5;
		const long long epoch = epochOf(test, given);
		const long long expected = wallClock::now() + secondsFromNow;
		test.check(label, std::llabs(epoch - expected) <= MOST_SECONDS_LATE,
			"epoch " + std::to_string(epoch) + ", expected about " + std::to_string(expected));
	}

	void countedFromNow(testCase& test) {
		const std::vector<std::pair<std::string, long long>> times = {{"now UTC", 0}, {"now EST", 0}, {"now +05:30:15", 0},
			{"now Asia/Tokyo", 0}, {"2 hours ago PST", -2 * HOUR}, {"+3 hours JST", 3 * HOUR}};
		for(const auto& [given, seconds] : times) checkCounted(test, "'" + given + "' counts from now", given, seconds);
		checkCounted(test, "milliseconds ago are past", "9000ms ago", -9);
		checkCounted(test, "200,000,000,000 days", "200000000000 days ago", -200000000000 * DAY);
		// The most digits of each unit that are computed.
		const std::vector<std::pair<std::string, long long>> farAmounts = {{"99999999999999 microseconds", 99999999},
			{"99999999999999 ms", 99999999999}, {"99999999999999 seconds", 99999999999999},
			{"99999999999999 minutes", 5999999999999940}, {"9999999999999 hours", 35999999999996400}};
		for(const auto& [amount, seconds] : farAmounts) checkCounted(test, amount + " ago", amount + " ago", -seconds);
	}

	// Ten in the evening of the day it is now, eight hours behind UTC.
	long long tenThisEvening() {
		const std::string zone = "-08:00";
		const wallClock::moment today = wallClock::at(wallClock::now(), zone);
		return wallClock::epochOf(today.year, today.month, today.day, 22, 0, 0, zone);
	}

	void daysAndZones(testCase& test) {
		long long expected = tenThisEvening();
		long long answered = epochOf(test, "today 10pm PST");
		if(expected != tenThisEvening()) {
			// Midnight passed between the two.
			expected = tenThisEvening();
			answered = epochOf(test, "today 10pm PST");
		}
		test.same("today is today in the zone named", answered, expected);
		test.answers("a date without a time is midnight",
			test.ft({"time", "--at", "2026-12-25", "--to", "2026-12-26 00:00"}), 0,
			"to is 1d after at (86400 seconds)");
		const programAnswer inTokyo = test.ft({"time", "--in-zone", "Asia/Tokyo", "--at", "2026-12-25"});
		test.check("in the zone assumed for it too", text::contains(inTokyo.all(), "2026-12-24T15:00:00Z"), inTokyo.all());
		test.answers("as is a month", timeAt(test, "2026-12"), 0, "2026-12-01T00:00:00Z");
		const std::vector<std::pair<std::string, std::string>> offsets = {{"KST", "+09:00"},
			{"HDT", "-09:00"}, {"NDT", "-02:30"}};
		for(const auto& [abbreviation, offset] : offsets) {
			test.same("the offset of " + abbreviation, epochOf(test, "2026-07-01 10:00 " + abbreviation),
				wallClock::epochOf(2026, 7, 1, 10, 0, 0, offset));
		}
		// An hour that comes twice, written out, is the first of the two on every day of the year.
		const std::string firstOfTwo = "2026-11-01T05:30:00Z";
		const std::string withZone = "2026-11-01 01:30 America/New_York";
		test.answers("the first of two hours: " + withZone, timeAt(test, withZone), 0, firstOfTwo);
		const std::string alone = "2026-11-01 01:30";
		test.answers("the first of two hours: " + alone, test.ft({"time", "--in-zone", "America/New_York", "--at", alone}), 0,
			firstOfTwo);
	}

	void timesNoClockReaches(testCase& test) {
		for(const std::string& given : Strings{"9999999999999 years", "+99999999999999-01-01", "-9999999999999999999-01-01",
			"@9223372036854775807 +9 days", "1 hour @9223372036854775807", "@-9223372036854775808", "@99999999999999999999",
			text::repeat("9999999999999 hours ", 300)}) {
			test.answers("a time no clock reaches: " + given.substr(0, 40), timeAt(test, given), 1, "could not read");
		}
		for(const std::string unit : {"microseconds", "ms", "seconds", "minutes", "hours", "days", "weeks", "fortnights",
			"months", "years", "weekdays", "mondays"}) {
			for(const std::string digits : {"999999999999999999", "99999999999999999999999"}) {
				const std::string given = digits + " " + unit + " ago";
				test.answers(given + " is refused", timeAt(test, given), 1, "could not read '" + given + "' as a time;");
			}
		}
		test.answers("so are days past the furthest year", timeAt(test, "99999999999999 days ago"), 1, "could not read");
		test.answers("nanoseconds past a long long", timeAt(test, "9999999999999999999ns"), 0, "epoch 9999999999");
	}

	struct writtenTime {
		std::string given;
		int day;
		int hour;
		int minute;
		int second;
	};

	void digitsRunTogether(testCase& test) {
		for(const std::string given : {"99999999999999-01-01", "999999999999", "2026-12-0812 days",
			"2026-12-08 10:00:0012 days", "2026-12-08 10:00:001015"}) {
			test.answers("no number is read as two: " + given, timeAt(test, given), 1, "could not read");
		}
		// What strtotime() makes of each, all in December 2026.
		const std::vector<writtenTime> times = {{"20261224101500", 24, 10, 15, 0}, {"202612241015", 24, 10, 15, 0},
			{"20261224T101500", 24, 10, 15, 0}, {"2026-12-0810:15:30", 8, 10, 15, 30}, {"8 Dec 202610:15", 8, 10, 15, 0},
			{"2026-12-08-3 days", 5, 0, 0, 0}, {"2026-12-08 12 days", 20, 0, 0, 0}};
		for(const writtenTime& time : times) {
			test.same("as PHP reads it: " + time.given, epochOf(test, time.given + " UTC"),
				wallClock::epochOf(2026, 12, time.day, time.hour, time.minute, time.second, "UTC"));
		}
	}

	void agesOfFiles(testCase& test) {
		test.write("dated-hours/new.txt", "x");
		test.write("dated-hours/old.txt", "x");
		const long long now = wallClock::now();
		test.setTime("dated-hours/new.txt", now - HOUR / 2);
		test.setTime("dated-hours/old.txt", now - 3 * HOUR / 2);
		const auto newerThan = [&test](const std::string& when) { return test.ft({"find", "--newer", when, "dated-hours"}); };
		test.answers("find counts from now in a zone named", newerThan("1 hour ago UTC"), 0, "1 file");
		test.answers("an age before the first file is one", newerThan("99999999999w"), 0, "2 files");
		test.answers("find takes no date that does not exist", newerThan("2026-02-30"), 1, "not 2026-02-30");

		// A zone whose clocks went back half an hour ago, so that this hour is the second of the two.
		const long long wentBack = now + HOUR / 2;
		const int summerBegins = (wallClock::at(wentBack, "UTC").yearDay + 180) % 365;
		testEnvironment::set("FT_ZONE",
			"AAA0BBB," + std::to_string(summerBegins) + "/0," + wallClock::format("z/H:i:s", wentBack, "UTC"));
		for(const std::string when : {"1 hour ago", "now -1 hour"}) {
			test.answers("find counts '" + when + "' in an hour that comes twice", newerThan(when), 0, "1 file");
		}
	}

	// 99999999999999999999h came to an hour from now, so that every file was older.
	void agesTooGreat(testCase& test) {
		test.write("dated-hours/new.txt", "x");
		const std::vector<std::pair<std::string, std::string>> commands = {{"find", "--older"}, {"find", "--newer"},
			{"ls", "--newer"}, {"du", "--newer"}};
		for(const std::string age : {"99999999999999999999h", "9223372036854775807s", "153722867280913000m",
			"99999999999999999d", "15250284452472w"}) {
			for(const auto& [name, flag] : commands) {
				test.answers(name + " " + flag + " refuses the age " + age, test.ft({name, flag, age, "dated-hours"}), 1,
					flag + " " + age + " goes back more than 3 billion years");
			}
		}
	}

	// Every part once cost a look through all that came before it.
	void manyAmounts(testCase& test) {
		const programAnswer some = timeAt(test, text::repeat("+1 day ", 4000));
		const programAnswer many = timeAt(test, text::repeat("+1 day ", 16000));
		test.answers("many amounts are added up", many, 0, "in 16000d");
		test.check("four times as many take no eight times as long", many.processorSeconds < 8 * some.processorSeconds,
			text::format("%.2f s after %.2f s", many.processorSeconds, some.processorSeconds));
	}

	const testGroup GROUP("data", {{"times counted from now", countedFromNow}, {"days and zones", daysAndZones},
		{"times no clock reaches", timesNoClockReaches}, {"digits run together", digitsRunTogether},
		{"ages of files", agesOfFiles}, {"ages too great", agesTooGreat},
		{"many amounts", manyAmounts, company::none}});
}
