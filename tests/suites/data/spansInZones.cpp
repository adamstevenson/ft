// The span ft time gives between two times: its fraction of a second, and both of its ends in the zones asked for.
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	void inUtc() {
		testEnvironment::set("TZ", "UTC");
		testEnvironment::set("FT_ZONE", "UTC");
	}

	// The span is what the verdict says after "to is ".
	void spans(testCase& test, const std::string& at, const std::string& to, const std::string& span) {
		const programAnswer answer = test.ft({"time", "--at", at, "--to", to, "--in-zone", "UTC"});
		test.check("from '" + at + "' to '" + to + "'", answer.exit == 0 && answer.verdict() == "to is " + span, answer.all());
	}

	void fractionsOfEpochs(testCase& test) {
		inUtc();
		spans(test, "1733670000100", "1733670000900", "0.8s after at (0.8 seconds)");
		spans(test, "1733670000900", "1733670000100", "0.8s before at (-0.8 seconds)");
		spans(test, "1733670000900", "1733670002100", "1.2s after at (1.2 seconds)");
		spans(test, "1733670002100", "1733670000900", "1.2s before at (-1.2 seconds)");
		spans(test, "1733670000", "1733670060005", "1m 0.005s after at (60.005 seconds)");
		spans(test, "1733670000100ms", "1733670000100250us", "0.00025s after at (0.00025 seconds)");
		spans(test, "1733670000000001000ns", "1733670000", "0.000001s before at (-0.000001 seconds)");
	}

	void fractionsOfWrittenTimes(testCase& test) {
		inUtc();
		spans(test, "2026-12-08T15:42:05.25Z", "2026-12-08T15:42:06Z", "0.75s after at (0.75 seconds)");
		spans(test, "2026-12-08 15:42:05.25", "2026-12-09 16:42:05.5", "1d 1h 0.25s after at (90000.25 seconds)");
		spans(test, "@1733670000.5", "1733670001", "0.5s after at (0.5 seconds)");
		spans(test, "@-0.5", "@0.25", "0.75s after at (0.75 seconds)");
		spans(test, "now", "+1500 ms", "1.5s after at (1.5 seconds)");
		spans(test, "now", "1500 ms ago", "1.5s before at (-1.5 seconds)");
	}

	void wholeSeconds(testCase& test) {
		inUtc();
		spans(test, "1733670000", "1733670090", "1m 30s after at (90 seconds)");
		spans(test, "1733670000", "1733670000", "0s after at (0 seconds)");
		const programAnswer alike = test.ft({"time", "--at", "1733670000500", "--to", "1733670002500"});
		test.check("two like fractions leave a span of whole seconds as it was", alike.exit == 0 && alike.output ==
			"to is 2s after at (2 seconds)\nat  2024-12-08 15:00:00 UTC (UTC+0) Sunday\n"
			"to  2024-12-08 15:00:02 UTC (UTC+0) Sunday\nnote: Read 1733670000500 as epoch milliseconds.\n"
			"note: Read 1733670002500 as epoch milliseconds.\n", alike.all());
	}

	void endsOfAFraction(testCase& test) {
		inUtc();
		const programAnswer shown = test.ft({"time", "--at", "1733670000100", "--to", "1733670000900", "Asia/Tokyo"});
		test.check("both ends show the fraction that sets them apart", shown.says("\nat  2024-12-08 15:00:00.1 UTC (UTC+0) ")
			&& shown.says("\nto  2024-12-08 15:00:00.9 UTC (UTC+0) "), shown.all());
		test.check("in each zone too", shown.says("\nat  Asia/Tokyo  2024-12-09 00:00:00.1 JST (UTC+9) Monday\n")
			&& shown.says("\nto  Asia/Tokyo  2024-12-09 00:00:00.9 JST (UTC+9) Monday\n"), shown.all());
		const programAnswer recorded = test.ft({"--records", "time", "--at", "1733670000900", "--to", "1733670000100",
			"Asia/Tokyo"});
		test.same("a pipe step reads the fraction, and nothing of the zones", recorded.json()["data"], "-0.8\n");
	}

	// The clocks of New York went forward between the two.
	void endsInZones(testCase& test) {
		inUtc();
		const Strings span = {"time", "--at", "2026-03-08T06:19:00Z", "--to", "2026-03-08T08:17:00Z"};
		const std::string inUtcAlone = "to is 1h 58m after at (7080 seconds)\nat  2026-03-08 06:19:00 UTC (UTC+0) Sunday\n"
			"to  2026-03-08 08:17:00 UTC (UTC+0) Sunday\n";
		const programAnswer alone = test.ft(span);
		test.same("without zones only UTC is shown", alone.output, inUtcAlone);
		Strings zoned = span;
		for(const std::string zone : {"america/new_york", "UTC", "Asia/Dubai", "America/New_York"}) zoned.push_back(zone);
		const programAnswer shown = test.ft(zoned);
		test.same("each zone asked for shows both ends once, below UTC", shown.output, inUtcAlone
			+ "at  America/New_York  2026-03-08 01:19:00 EST (UTC-5) Sunday\n"
			"to  America/New_York  2026-03-08 04:17:00 EDT (UTC-4) Sunday\n"
			"at  Asia/Dubai        2026-03-08 10:19:00 (UTC+4) Sunday\n"
			"to  Asia/Dubai        2026-03-08 12:17:00 (UTC+4) Sunday\n");
	}

	void unknownZones(testCase& test) {
		inUtc();
		const programAnswer refused = test.ft({"time", "--at", "1733670000", "--to", "1733670060", "Asia/Tokyo", "Mars/Base"});
		test.answers("an unknown zone is refused beside a span too", refused, 1, "unknown time zone 'Mars/Base'");
		test.same("and no span is printed", refused.output, "");
	}

	const testGroup GROUP("data", {{"spans with fractions of epochs", fractionsOfEpochs},
		{"spans with fractions of written times", fractionsOfWrittenTimes}, {"spans of whole seconds", wholeSeconds},
		{"ends of a span with a fraction", endsOfAFraction}, {"ends of a span in zones", endsInZones},
		{"spans in unknown zones", unknownZones}});
}
