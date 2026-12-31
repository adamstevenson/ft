// Times that were read as another time than the one written, or refused though they are plain: a year alone, a weekday
// that is not the date's, abbreviations several zones share, months without a day, offsets after UTC, amounts beside a
// day, and hours the clocks skip.
#include "dateText.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

namespace {
	using Readings = std::vector<std::pair<std::string, std::string>>;

	// 2026-12-28 10:00:00 UTC, a monday.
	constexpr long long MONDAY = 1798452000;

	void inUtc() {
		testEnvironment::set("TZ", "UTC");
		testEnvironment::set("FT_ZONE", "UTC");
	}

	// The moment a text means on that monday, "nothing" for one that is refused.
	std::string onMonday(const std::string& given) {
		const std::optional<long long> epoch = dateText::epochOf(given, MONDAY, "UTC");
		if(!epoch) return "nothing";
		return wallClock::format("Y-m-d H:i:s", *epoch, "UTC");
	}

	void readsOnMonday(testCase& test, const Readings& readings) {
		for(const auto& [given, moment] : readings) test.same("'" + given + "' on a monday", onMonday(given), moment);
	}

	programAnswer timeAt(const testCase& test, const std::string& given) {
		return test.ft({"time", "--at", given});
	}

	void shows(testCase& test, const std::string& given, const std::string& moment) {
		test.answers("'" + given + "' is read", timeAt(test, given), 0, moment + ", epoch ");
	}

	void refuses(testCase& test, const std::string& given, const std::string& reason) {
		test.same("'" + given + "' means no moment", onMonday(given), "nothing");
		test.answers("'" + given + "' is refused", timeAt(test, given), 1,
			"could not read '" + given + "' as a time: " + reason);
	}

	void yearsAlone(testCase& test) {
		inUtc();
		refuses(test, "2025", "it may be a year or 20:25; write 2025-01-01 or 20:25");
		refuses(test, "1930", "it may be a year or 19:30; write 1930-01-01 or 19:30");
		test.same("blanks beside it change nothing", onMonday(" 1930 "), "nothing");
		refuses(test, "1999", "it is a year alone; write 1999-01-01");
		readsOnMonday(test, {{"0930", "2026-12-28 09:30:00"}, {"2130", "2026-12-28 21:30:00"},
			{"2026-12-08 2025", "2026-12-08 20:25:00"}, {"Dec 8 10:00 2025", "2025-12-08 10:00:00"},
			{"20:25", "2026-12-28 20:25:00"}});
		test.write("dated/today", "x");
		test.answers("find selects no files of today for it", test.ft({"find", "--older", "2025", "dated"}), 1,
			"--older takes a date");
		test.answers("cron counts no runs from it", test.ft({"cron", "--from", "2025"}), 1, "it may be a year or 20:25");
	}

	void weekdaysOfOtherDates(testCase& test) {
		inUtc();
		const std::string reason = "2026-12-08 is a Tuesday, not a Monday";
		for(const std::string given : {"Mon, 08 Dec 2026 15:42:05 GMT", "2026-12-08 monday", "Mon Dec 8 15:42:05 2026",
			"Mon Dec 8 15:42:05 UTC 2026"}) {
			refuses(test, given, reason);
		}
		readsOnMonday(test, {{"Tue, 08 Dec 2026 15:42:05 GMT", "2026-12-08 15:42:05"},
			{"2026-12-28 next monday", "2027-01-04 00:00:00"}, {"2026-12-08 last monday", "2026-12-07 00:00:00"},
			{"2026-12-08 2 monday", "2026-12-21 00:00:00"}, {"2026-12-08 monday next week", "2026-12-14 00:00:00"},
			{"2026-12-08 monday +1 week", "2026-12-21 00:00:00"}, {"2026-12-08 weekday", "2026-12-14 00:00:00"},
			{"monday december 2026", "2026-12-07 00:00:00"}, {"monday 8 december", "2026-12-14 00:00:00"}});
	}

	void sharedAbbreviations(testCase& test) {
		inUtc();
		const Readings notes = {{"IST", "Read IST as +02:00 (Israel); write +05:30 for India or +01:00 for Ireland."},
			{"CST", "Read CST as -06:00 (US Central); write +08:00 for China or -05:00 for Cuba."},
			{"BST", "Read BST as +01:00 (British Summer Time); write +06:00 for Bangladesh."},
			{"AST", "Read AST as -04:00 (Atlantic); write +03:00 for Arabia."}};
		for(const auto& [name, note] : notes) {
			test.answers(name + " is noted", timeAt(test, "2026-12-08 15:00 " + name), 0, note);
			const std::optional<dateText::sharedZone> shared = dateText::checked("15:00 " + text::lower(name)).shared;
			test.check(name + " is marked in small letters too", shared && shared->name == name);
		}
		test.same("the offset stays", onMonday("2026-12-08 15:00 IST"), "2026-12-08 13:00:00");
		for(const std::string given : {"15:00 JST", "15:00 +0530 (IST)", "15:00 Asia/Kolkata", "15:00"}) {
			test.check("'" + given + "' is not marked", !dateText::checked(given).shared);
		}
	}

	void monthsWithoutADay(testCase& test) {
		inUtc();
		readsOnMonday(test, {{"last day of february", "2026-02-28 00:00:00"}, {"february", "2026-02-01 00:00:00"},
			{"first monday of january", "2026-01-05 00:00:00"}, {"last friday of march", "2026-03-27 00:00:00"},
			{"february 10", "2026-02-10 00:00:00"}, {"february 2027", "2027-02-01 00:00:00"}});
		test.answers("ft time reads one", timeAt(test, "last day of january"), 0, "-01-31T00:00:00Z, epoch ");
	}

	void offsetsAfterUtc(testCase& test) {
		inUtc();
		const Readings zones = {{"UTC+2", "10:00:00"}, {"UTC-08:00", "20:00:00"}, {"UTC+5:30", "06:30:00"},
			{"utc+0200", "10:00:00"}, {"GMT+2", "10:00:00"}, {"GMT+0200 Wed", "10:00:00"}, {"UTC+0200 Wed", "10:00:00"}};
		for(const auto& [zone, time] : zones) {
			shows(test, "2026-07-08 12:00 " + zone, "2026-07-08T" + time.substr(0, 8) + "Z");
			test.same("dateText reads " + zone, onMonday("2026-07-08 12:00 " + zone), "2026-07-08 " + time);
		}
		readsOnMonday(test, {{"2026-07-08 12:00 UTC+1 day", "2026-07-09 12:00:00"},
			{"2026-07-08 12:00 UTC+10 days", "2026-07-18 12:00:00"}, {"2026-07-08 12:00 UTC-1week", "2026-07-01 12:00:00"},
			{"2026-07-08 12:00 UTC+2h", "2026-07-08 14:00:00"}});
		test.answers("--to UTC+2 asks for --at there", test.ft({"time", "--at", "2026-12-08 15:00 UTC", "--to", "UTC+2"}), 0,
			"2026-12-08 17:00:00 (UTC+2)");
	}

	void shortAmounts(testCase& test) {
		inUtc();
		readsOnMonday(test, {{"-2h", "2026-12-28 08:00:00"}, {"+30m", "2026-12-28 10:30:00"},
			{"-45s", "2026-12-28 09:59:15"}, {"-3d", "2026-12-25 10:00:00"}, {"+2w", "2027-01-11 10:00:00"},
			{"now-2h", "2026-12-28 08:00:00"}, {"-1d -2h", "2026-12-27 08:00:00"}, {"tomorrow +9h", "2026-12-29 09:00:00"},
			{"2026-12-08 12:00 -30m", "2026-12-08 11:30:00"}, {"2026-12-08T12:00:00.5+2h", "2026-12-08 14:00:00"},
			{"-1500ms", "2026-12-28 09:59:58"}, {"2026-12-08 12:00 -2", "2026-12-08 14:00:00"}});
		test.answers("ft time reads -2h", timeAt(test, "-2h"), 0, "that is 2h ago");
		test.write("dated/today", "x");
		test.answers("and find does", test.ft({"find", "--newer", "-2h", "dated"}), 0, "1 file");
		test.answers("an amount no clock reaches is refused", timeAt(test, "-99999999999999999999w"), 1, "could not read");
	}

	void bracketedZones(testCase& test) {
		inUtc();
		const Readings zones = {{"+0000 (UTC)", "15:00:00"}, {"+0200 (CEST)", "13:00:00"}, {"-0800 (PST)", "23:00:00"},
			{"+0800 (CST)", "07:00:00"}, {"+0530 (IST)", "09:30:00"}, {"GMT+0100 (CET)", "14:00:00"}};
		for(const auto& [zone, time] : zones) {
			shows(test, "Tue, 08 Dec 2026 15:00:00 " + zone, "2026-12-08T" + time + "Z");
		}
		for(const std::string zone : {"+0200 (PST)", "+0000 UTC", "UTC PST", "+0000 (Nowhere)"}) {
			test.same("two zones stay refused: " + zone, onMonday("2026-12-08 15:00 " + zone), "nothing");
		}
	}

	void amountsBesideADay(testCase& test) {
		inUtc();
		readsOnMonday(test, {{"1 week tomorrow", "2027-01-05 00:00:00"}, {"tomorrow 1 week", "2027-01-05 00:00:00"},
			{"+2 days yesterday", "2026-12-29 00:00:00"}, {"+1 day 2026-W05", "2026-01-27 00:00:00"},
			{"2026-W05 +1 day", "2026-01-27 00:00:00"}, {"next monday -1 day", "2027-01-03 00:00:00"},
			{"-1 day next monday", "2027-01-03 00:00:00"}, {"next monday", "2027-01-04 00:00:00"},
			{"last monday +8 days", "2026-12-29 00:00:00"}, {"last monday of january 2027 +8 days", "2027-02-02 00:00:00"},
			{"monday -1 week", "2026-12-21 00:00:00"}, {"2 mondays ago", "2026-12-14 10:00:00"},
			{"last friday", "2026-12-25 00:00:00"}});
		test.answers("ft time keeps the week", test.ft({"time", "--at", "tomorrow", "--to", "1 week tomorrow"}), 0,
			"to is 7d after at");
		shows(test, "+1 day 2026-W05", "2026-01-27T00:00:00Z");
	}

	// The clocks of New York go from 02:00 to 03:00 on 2026-03-08, and Samoa left out 2011-12-30.
	void timesTheClocksSkip(testCase& test) {
		inUtc();
		const std::string note = "The clocks go forward over 2026-03-08 02:30:00, so it was read as 2026-03-08 03:30:00.";
		const auto inNewYork = [&test](const std::string& given) {
			return test.ft({"time", "--in-zone", "America/New_York", "--at", given});
		};
		const programAnswer skipped = inNewYork("2026-03-08 02:30");
		test.answers("the time stays an hour on", skipped, 0, "2026-03-08T07:30:00Z");
		test.answers("and a note says so", skipped, 0, note);
		test.answers("also with the zone in the text", timeAt(test, "2026-03-08 02:30 America/New_York"), 0, note);
		test.check("the hour after has no such note", !inNewYork("2026-03-08 03:30").says("go forward"));
		test.check("nor has one that comes twice", !inNewYork("2026-11-01 01:30").says("go forward"));
		test.check("nor one with its offset", !timeAt(test, "2026-03-08 02:30 -05:00").says("go forward"));
		test.check("nor one that an amount moves on",
			!dateText::skippedIn("2026-03-08 01:30 +5000 ms +1 hour", MONDAY, "America/New_York"));
		const std::optional<dateText::skippedTime> day = dateText::skippedIn("2011-12-30 10:00", MONDAY, "Pacific/Apia");
		test.check("a day left out is named", day && day->written == "2011-12-30 10:00:00"
			&& day->taken == "2011-12-31 10:00:00");
	}

	const testGroup GROUP("data", {{"years alone", yearsAlone}, {"weekdays of other dates", weekdaysOfOtherDates},
		{"abbreviations several zones share", sharedAbbreviations}, {"months without a day", monthsWithoutADay},
		{"offsets after UTC", offsetsAfterUtc}, {"amounts of one letter", shortAmounts},
		{"zones in brackets", bracketedZones}, {"amounts beside a day", amountsBesideADay},
		{"times the clocks skip", timesTheClocksSkip}});
}
