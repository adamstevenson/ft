// ft time: a moment in several zones, the span between two, and the times and zones it refuses. 1796787000 is
// 2026-12-09 03:30:00 UTC, which is still 22:30 on the day before in New York. Now moves, so it is checked for its
// shape only.
#include "answerWords.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	using namespace answerWords;

	// The zone of the machine, which gets a line of its own when it is not UTC, and the user's own.
	void inUtc() {
		testEnvironment::set("TZ", "UTC");
		testEnvironment::set("FT_ZONE", "America/New_York");
	}

	void now(testCase& test) {
		inUtc();
		const programAnswer answer = test.ft({"time"});
		test.check("time with no args prints now in UTC with its weekday", answer.exit == 0
			&& regex::matches(R"(~^UTC +\d{4}-\d\d-\d\d \d\d:\d\d:\d\d UTC \(UTC\+0\) [A-Z][a-z]+day$~m)",
			answer.output), answer.all());
		test.check("time with no args adds the zone FT_ZONE names", regex::matches(
			R"(~^America/New_York +\d{4}-\d\d-\d\d \d\d:\d\d:\d\d E[SD]T \(UTC-[45]\) [A-Z][a-z]+day$~m)",
			answer.output), answer.all());
		test.check("time with no args starts with ISO 8601 UTC and the epoch seconds",
			regex::matches(R"(~^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ, epoch \d{10}\n~)", answer.output), answer.all());
		test.check("time leaves out the machine zone when it is UTC", !answer.says("(local)"), answer.all());
	}

	void epochs(testCase& test) {
		inUtc();
		const programAnswer seconds = test.ft({"time", "--at", "1796787000"});
		test.check("time --at reads ten digits as epoch seconds and says so", seconds.exit == 0
			&& seconds.says("Read 1796787000 as epoch seconds."), seconds.all());
		test.check("time --at shows the moment in UTC", seconds.says("2026-12-09 03:30:00 UTC (UTC+0) Wednesday"),
			seconds.all());
		test.check("time --at shows the moment in New York", seconds.says("2026-12-08 22:30:00 EST (UTC-5) Tuesday"),
			seconds.all());
		test.check("time --at says when New York is still on the day before",
			seconds.says("It is 2026-12-09 in UTC but still 2026-12-08 in America/New_York."), seconds.all());
		test.check("time --at says how far the moment is from now", regex::matches(
			R"(~^2026-12-09T03:30:00Z, epoch 1796787000; that is (in )?\d+[dhms]( \d+[dhms])?( ago)?$~m)", seconds.output),
			seconds.all());
		const programAnswer milliseconds = test.ft({"time", "--at", "1796787000000"});
		test.check("time --at reads thirteen digits as epoch milliseconds", milliseconds.exit == 0
			&& hasAll(milliseconds.output, {"as epoch milliseconds", "2026-12-09 03:30:00 UTC"}), milliseconds.all());
	}

	void writtenTimes(testCase& test) {
		inUtc();
		const std::string moment = "2026-12-09 03:30:00 UTC (UTC+0)";
		const programAnswer bare = test.ft({"time", "--at", "2026-12-09 03:30:00"});
		test.check("time --at reads a MySQL time as UTC and says it assumed so", bare.exit == 0
			&& hasAll(bare.output, {"Read '2026-12-09 03:30:00' as UTC, since it names no zone", moment}), bare.all());
		const programAnswer zoned = test.ft({"time", "--in-zone", "America/New_York", "--at", "2026-12-08 22:30:00"});
		test.check("time --in-zone reads a time that names no zone in that zone", zoned.exit == 0
			&& hasAll(zoned.output, {"as America/New_York, since it names no zone", moment}), zoned.all());
		const programAnswer offset = test.ft({"time", "--at", "2026-12-08T22:30:00-05:00"});
		test.check("time --at honours the offset an ISO 8601 time carries, with no assumption to report", offset.exit == 0
			&& offset.says(moment) && !offset.says("Read"), offset.all());
		const programAnswer past = test.ft({"time", "--at", "-3 days"});
		test.check("time --at reads a relative phrase against the same now it reports from", past.exit == 0
			&& regex::matches(R"(~^\S+Z, epoch \d+; that is 3d ago$~m)", past.output), past.all());
		const programAnswer future = test.ft({"time", "--at", "+90 minutes"});
		test.check("time --at says how soon a future time is", regex::matches("~; that is in 1h 30m$~m", future.output),
			future.all());
	}

	// The clocks of London go from 02:00 back to 01:00 on 2026-10-25.
	void timesThatOccurTwice(testCase& test) {
		inUtc();
		const programAnswer twice = test.ft({"time", "--in-zone", "Europe/London", "--at", "2026-10-25 01:30"});
		test.check("time --at gives the first and names the second", twice.exit == 0
			&& text::startsWith(twice.output, "2026-10-25T00:30:00Z, epoch 1792888200")
			&& twice.says("the second is 2026-10-25T01:30:00Z, epoch 1792891800"), twice.all());
		const programAnswer once = test.ft({"time", "--in-zone", "Europe/London", "--at", "2026-10-25 02:30"});
		test.check("a time that occurs once gets no such note", once.exit == 0 && !once.says("twice"), once.all());
		const programAnswer exact = test.ft({"time", "--at", "2026-10-25T01:30:00+01:00", "Europe/London"});
		test.check("nor does one with its offset", exact.exit == 0 && !exact.says("twice"), exact.all());
	}

	void namedZones(testCase& test) {
		inUtc();
		const programAnswer named = test.ft({"time", "--at", "1796787000", "Asia/Kolkata", "europe/london"});
		test.check("time shows the zones named, with a half-hour offset written out", named.exit == 0
			&& named.says("2026-12-09 09:00:00 IST (UTC+5:30) Wednesday"), named.all());
		test.check("time matches a zone name without regard to case", named.says("Europe/London "), named.all());
		test.check("time shows only the zones named, not the default as well", !named.says("America/New_York"), named.all());
		const programAnswer ahead = test.ft({"time", "--at", "1796769000", "Asia/Tokyo"});
		test.check("time says when a zone is already on the next day",
			ahead.says("It is 2026-12-08 in UTC but already 2026-12-09 in Asia/Tokyo."), ahead.all());
		const programAnswer local = test.ft({"time", "--at", "1796787000"},
			{.environment = testEnvironment::with({{"TZ", "Asia/Tokyo"}})});
		test.check("time adds the machine zone from TZ when it is not UTC", regex::matches(
			R"(~^Asia/Tokyo \(local\) +2026-12-09 12:30:00 JST \(UTC\+9\) Wednesday$~m)", local.output), local.all());
	}

	// TZ and FT_ZONE may hold a rule as POSIX writes one, which no list of zones has.
	void zonesGivenAsRules(testCase& test) {
		const std::string rule = "EST5EDT,M3.2.0,M11.1.0";
		const programAnswer machine = test.ft({"time", "--at", "1796787000"},
			{.environment = testEnvironment::with({{"TZ", rule}, {"FT_ZONE", "UTC"}})});
		test.check("time adds the machine zone when TZ is a rule",
			machine.says("\n" + rule + " (local)  2026-12-08 22:30:00 EST (UTC-5) Tuesday\n"), machine.all());
		const programAnswer own = test.ft({"time", "--at", "1796787000"},
			{.environment = testEnvironment::with({{"TZ", "UTC"}, {"FT_ZONE", rule}})});
		test.check("time shows the zone of FT_ZONE when that is a rule",
			own.says("\n" + rule + "  2026-12-08 22:30:00 EST (UTC-5) Tuesday\n"), own.all());
		const programAnswer utc = test.ft({"time", "--at", "1796787000"},
			{.environment = testEnvironment::with({{"TZ", "UTC0"}, {"FT_ZONE", "UTC"}})});
		test.check("a rule that is UTC gets no line of its own", utc.exit == 0 && !utc.says("UTC0"), utc.all());
	}

	// Debian keeps no file for US/Eastern, and the C library alone would show UTC for it.
	void oldNameInTz(testCase& test) {
		test.write("dated.txt", "");
		test.setTime("dated.txt", 1796787000);
		for(const std::string zone : {"US/Eastern", ":US/Eastern"}) {
			const programAnswer listed = test.ft({"ls", "dated.txt"},
				{.environment = testEnvironment::with({{"TZ", zone}, {"FT_ZONE", std::nullopt}})});
			test.answers("dates are shown in the zone that TZ=" + zone + " stands for", listed, 0, "2026-12-08 22:30");
		}
	}

	// The C library shows UTC for such a TZ and says nothing.
	void unknownNameInTz(testCase& test) {
		test.write("dated.txt", "");
		test.setTime("dated.txt", 1796787000);
		const std::string noted = "note: TZ names no time zone: 'Mars/City', so dates are in UTC";
		const programOptions onMars =
			{.environment = testEnvironment::with({{"TZ", "Mars/City"}, {"FT_ZONE", std::nullopt}})};
		const programAnswer listed = test.ft({"ls", "dated.txt"}, onMars);
		test.check("ls shows UTC and says why", listed.says("2026-12-09 03:30") && listed.says(noted), listed.all());
		const programAnswer time = test.ft({"time", "--at", "1796787000"}, onMars);
		test.check("time does so too, and takes the name for no zone",
			time.says(noted) && !time.says("Mars/City (local)"), time.all());
		const programAnswer found = test.ft({"grep", "x", "dated.txt"}, onMars);
		test.check("a command that shows no date says nothing of it", !found.says("Mars"), found.all());
		const programAnswer own = test.ft({"ls", "dated.txt"},
			{.environment = testEnvironment::with({{"TZ", "Mars/City"}, {"FT_ZONE", "Asia/Tokyo"}})});
		test.check("nor does one that FT_ZONE gives a zone",
			own.says("2026-12-09 12:30") && !own.says("Mars"), own.all());
	}

	void spans(testCase& test) {
		inUtc();
		const programAnswer after = test.ft({"time", "--at", "2026-12-08 10:00:00", "--to", "2026-12-09 13:30:15"});
		test.check("time --to prints the span in units and in seconds", after.exit == 0
			&& text::startsWith(after.output, "to is 1d 3h 30m 15s after at (99015 seconds)\n"), after.all());
		test.check("time --to shows both ends", hasAll(after.output, {"at  2026-12-08 10:00:00 UTC (UTC+0) Tuesday",
			"to  2026-12-09 13:30:15 UTC (UTC+0) Wednesday"}), after.all());
		const programAnswer before = test.ft({"time", "--at", "2026-12-09 13:30:15", "--to", "2026-12-08 10:00:00"});
		test.check("time --to says when to comes before at",
			text::startsWith(before.output, "to is 1d 3h 30m 15s before at (-99015 seconds)\n"), before.all());
		const programAnswer zone = test.ft({"time", "--at", "2026-03-08T08:28:24Z", "--to", "America/Chicago"});
		test.check("time --to a zone gives --at in that zone", zone.exit == 0
			&& text::startsWith(zone.output, "2026-03-08T08:28:24Z, epoch ")
			&& regex::matches("~^America/Chicago +2026-03-08 03:28:24 CDT~m", zone.output), zone.all());
	}

	// The clocks of New York and Chicago went forward on 2026-03-08, so the zone a time is read in changes the span.
	void spansInAnAssumedZone(testCase& test) {
		inUtc();
		const std::string start = "2026-03-08 01:19:00";
		const std::string end = "2026-03-08 04:17:00";
		const programAnswer assumed = test.ft({"time", "--at", start, "--to", end, "America/New_York"});
		test.check("a span read in an assumed zone while zones= asks for another says so on its verdict",
			text::startsWith(assumed.output, "to is 2h 58m after at (10680 seconds); at named no zone and was read as UTC; "
			"to named no zone and was read as UTC: zones= only picks the zones shown"), assumed.all());
		const programAnswer given = test.ft({"time", "--in-zone", "America/Chicago", "--at", start, "--to", end,
			"America/New_York"});
		test.check("and says nothing of it to a caller that named the zone",
			text::startsWith(given.output, "to is 1h 58m after at (7080 seconds)\n"), given.all());
		const programAnswer half = test.ft({"time", "--at", start + " America/Chicago", "--to", end});
		test.check("a span with one side zoned and the other not names the side read in the assumed zone",
			regex::matches(R"(~^to is [^\n]*; to named no zone and was read as UTC: ~)", half.output)
			&& !text::contains(half.verdict(), "at named no zone"), half.all());
	}

	void refuses(testCase& test, const std::string& label, const Strings& arguments, const Strings& words) {
		const programAnswer answer = test.ft(arguments);
		test.check(label, answer.exit == 1 && hasAll(answer.errors, words), answer.all());
	}

	void refusals(testCase& test) {
		inUtc();
		refuses(test, "time refuses an unknown zone, names it and shows one that works", {"time", "Mars/Base"},
			{"Mars/Base", "America/New_York"});
		refuses(test, "time offers the zone names that contain what was given", {"time", "New York"},
			{"did you mean America/New_York"});
		refuses(test, "time refuses an unknown in_zone", {"time", "--in-zone", "Mars/Base", "--at", "2026-12-08 10:00:00"},
			{"Mars/Base"});
		refuses(test, "time refuses a time it cannot read, names it and shows forms that work",
			{"time", "--at", "garbage words"}, {"'garbage words'", "tomorrow 9am"});
		refuses(test, "time names the part of a time it could not read", {"time", "--at", "tomorrow 9am xyz"},
			{"from 'xyz' on"});
		refuses(test, "time refuses a date that does not exist rather than rolling it over",
			{"time", "--at", "2026-02-30 10:00:00"}, {"2026-02-30"});
	}

	// Counted as the budget of ft-mcp counts a tool: the description and the compact inputSchema.
	void toolSize(testCase& test) {
		const Json tool = test.ft({"schema", "time"}).json();
		const std::string description = tool["description"].text();
		const std::size_t bytes = description.size() + tool["inputSchema"].plain().size();
		test.check("the ft_time description and schema stay within 600 bytes", !description.empty() && bytes <= 600,
			std::to_string(bytes) + " bytes");
	}

	const testGroup GROUP("unit", {{"time now", now}, {"time from an epoch", epochs}, {"time as written", writtenTimes},
		{"times that occur twice", timesThatOccurTwice},
		{"time in the zones named", namedZones}, {"time in a zone given as a rule", zonesGivenAsRules},
		{"dates with an old zone name in TZ", oldNameInTz}, {"dates with no zone name in TZ", unknownNameInTz},
		{"time spans", spans},
		{"time spans in an assumed zone", spansInAnAssumedZone}, {"time that is refused", refusals},
		{"time's schema is small", toolSize}});
}
