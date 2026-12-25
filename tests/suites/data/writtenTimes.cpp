// Times whose parts stand in another order, zones by every name they have, and years of more than four digits.
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

namespace {
	void inUtc() {
		testEnvironment::set("TZ", "UTC");
		testEnvironment::set("FT_ZONE", "UTC");
	}

	void shows(testCase& test, const std::string& given, const std::string& moment) {
		test.answers("'" + given + "' is read", test.ft({"time", "--at", given}), 0, moment + ", epoch ");
	}

	void refuses(testCase& test, const std::string& given) {
		test.answers("'" + given + "' is refused", test.ft({"time", "--at", given}), 1,
			"could not read '" + given + "'");
	}

	// Each pair is read in one call, so that both count from the same now.
	void timeBeforeItsDay(testCase& test) {
		inUtc();
		const std::vector<std::pair<std::string, std::string>> orders = {{"9am tomorrow", "tomorrow 9am"},
			{"3pm today", "today 3pm"}, {"15:00 yesterday", "yesterday 15:00"}, {"noon tomorrow", "tomorrow noon"},
			{"5pm friday", "friday 5pm"}, {"17:00 next monday", "next monday 17:00"},
			{"back of 7pm tomorrow", "tomorrow 19:15"}, {"12:00 noon tomorrow", "tomorrow 12:00"}};
		for(const auto& [timeFirst, dayFirst] : orders) {
			test.answers("'" + timeFirst + "' is '" + dayFirst + "'",
				test.ft({"time", "--at", timeFirst, "--to", dayFirst}), 0, "to is 0s after at");
		}
		shows(test, "2026-12-25 17:00 Fri UTC", "2026-12-25T17:00:00Z");
		shows(test, "17:00 25 Dec 2026 Friday UTC", "2026-12-25T17:00:00Z");
		shows(test, "15:00 first monday of january 2027 UTC", "2027-01-04T15:00:00Z");
		shows(test, "2026-12-25 12:00 midnight UTC", "2026-12-25T00:00:00Z");
		shows(test, "2026-12-25 Fri UTC", "2026-12-25T00:00:00Z");
		for(const std::string given : {"9am midnight", "9am noon", "9am back of 7pm", "9am @1733670000",
			"9am today 5pm"}) {
			refuses(test, given);
		}
	}

	void filesBeforeSuchATime(testCase& test) {
		inUtc();
		test.write("dated/morning", "x");
		test.setTime("dated/morning", wallClock::epochOf(2020, 1, 6, 8, 0, 0, "UTC"));
		const std::string when = "15:00 first monday of january 2020";
		test.answers("find takes the time before the day", test.ft({"find", "--older", when, "dated"}), 0, "1 file");
		test.answers("and so does ls", test.ft({"ls", "--newer", when, "dated"}), 2, "nothing to list");
	}

	void timeInAZoneOfItsOffset(testCase& test) {
		inUtc();
		const std::vector<std::pair<std::string, std::string>> zones = {{"PST", "2026-12-08 07:00:00 (UTC-8)"},
			{"EDT", "2026-12-08 11:00:00 (UTC-4)"}, {"(CST)", "2026-12-08 09:00:00 (UTC-6)"},
			{"+05:30", "2026-12-08 20:30:00 (UTC+5:30)"}, {"-0800", "2026-12-08 07:00:00 (UTC-8)"},
			{"GMT+3", "2026-12-08 18:00:00 (UTC+3)"}, {"MST", "2026-12-08 08:00:00 MST (UTC-7)"}};
		for(const auto& [zone, clock] : zones) {
			test.answers("--to " + zone + " gives --at there",
				test.ft({"time", "--at", "2026-12-08 15:00 UTC", "--to", zone}), 0, "\n" + zone + "  ");
			test.answers("with the clock of " + zone,
				test.ft({"time", "--at", "2026-12-08 15:00 UTC", "--to", zone}), 0, "  " + clock);
		}
		test.answers("a zone no clock is in now is refused", test.ft({"time", "--to", "AMT"}), 1,
			"unknown time zone 'AMT'");
		test.answers("now stays a time", test.ft({"time", "--at", "now", "--to", "now"}), 0, "to is 0s after at");
		test.answers("also in a zone", test.ft({"time", "--at", "now", "--to", "now PST"}), 0, "to is 0s after at");
	}

	void zonesByEveryName(testCase& test) {
		inUtc();
		const std::vector<std::pair<std::string, std::string>> zones = {{"US/Eastern", "16"}, {"Singapore", "04"},
			{"EST5EDT", "16"}, {"Etc/GMT+3", "15"}, {"Etc/GMT-3", "09"}, {"GMT0", "12"}, {"america/new_york", "16"},
			{"Portugal", "11"}, {"GB-Eire", "11"}, {"Asia/Tokyo", "03"}, {"EST", "17"}, {"GMT+3", "09"}};
		for(const auto& [zone, hour] : zones) {
			shows(test, "2026-07-08 12:00 " + zone, "2026-07-08T" + hour + ":00:00Z");
		}
		shows(test, "Jul 8 2026 12:00:00 US/Eastern", "2026-07-08T16:00:00Z");
		test.answers("a zone after a date without a year", test.ft({"time", "--at", "Jul 8 12:00:00 US/Eastern"}), 0,
			"-07-08T16:00:00Z, epoch ");
		test.answers("and a short one", test.ft({"time", "--at", "Jul 8 12:00:00 EST"}), 0, "-07-08T17:00:00Z, epoch ");
	}

	void amountsAfterAZone(testCase& test) {
		inUtc();
		shows(test, "2026-07-08 12:00 EST-3 days", "2026-07-05T17:00:00Z");
		shows(test, "2026-07-08 12:00 UTC+1 day", "2026-07-09T12:00:00Z");
		shows(test, "2026-07-08 12:00 Etc/GMT+3 days", "2026-07-11T12:00:00Z");
		shows(test, "2026-07-08 12:00 US/Eastern +3 days", "2026-07-11T16:00:00Z");
		refuses(test, "2026-07-08 12:00 Mars/City");
	}

	void yearsPastFourDigits(testCase& test) {
		inUtc();
		for(const std::string given : {"-0001-06-01T00:00:00Z", "-0044-03-15T00:00:00Z", "+10000-01-01T00:00:00Z",
			"-12345-01-01T00:00:00Z", "0000-01-01T00:00:00Z", "9999-12-31T00:00:00Z"}) {
			shows(test, given, given);
		}
		constexpr long long YEAR_10000 = 253402300800;
		test.same("the letter c has the sign too", wallClock::format("c", YEAR_10000, "UTC"),
			"+10000-01-01T00:00:00+00:00");
		test.same("the letter Y has none", wallClock::format("Y", YEAR_10000, "UTC"), "10000");
	}

	void datesAcrossSuchYears(testCase& test) {
		test.answers("already the year 10000", test.ft({"time", "--at", "9999-12-31T20:00:00Z", "Asia/Tokyo"}), 0,
			"It is 9999-12-31 in UTC but already 10000-01-01 in Asia/Tokyo.");
		test.answers("still the year 9999", test.ft({"time", "--at", "+10000-01-01T02:00:00Z", "America/New_York"}), 0,
			"It is 10000-01-01 in UTC but still 9999-12-31 in America/New_York.");
		test.answers("already the year 0", test.ft({"time", "--at", "-0001-12-31T20:00:00Z", "Asia/Tokyo"}), 0,
			"It is -0001-12-31 in UTC but already 0000-01-01 in Asia/Tokyo.");
	}

	const testGroup GROUP("data", {{"a time before its day", timeBeforeItsDay},
		{"files before such a time", filesBeforeSuchATime}, {"a time in a zone of its offset", timeInAZoneOfItsOffset},
		{"zones by every name", zonesByEveryName}, {"amounts after a zone", amountsAfterAZone},
		{"years past four digits", yearsPastFourDigits}, {"dates across such years", datesAcrossSuchYears}});
}
