// ft cron at the changes of the clock, the words and names of its day fields, a closed cron.daily and long files.
#include "testCase.h"

#include <unistd.h>

namespace {
	const std::string NEW_YORK = "CRON_TZ=America/New_York\n";

	programAnswer cronOf(const testCase& test, const std::string& from, const std::string& crontab) {
		return test.ft({"cron", "--from", from, "--stdin"}, {.input = crontab});
	}

	// In 2026 the clocks of New York go back at 06:00 UTC on 1 November and forward at 07:00 UTC on 8 March.
	void clockChanges(testCase& test) {
		const programAnswer twice = cronOf(test, "2026-11-01 06:02 UTC", NEW_YORK + "*/5 * * * * echo a\n");
		test.answers("cron runs every 5 minutes in the hour that comes twice", twice, 0, "next 2026-11-01 06:05 UTC");
		const programAnswer once = cronOf(test, "2026-11-01 06:02 UTC", NEW_YORK + "30 1 * * * echo a\n");
		test.answers("a job at a fixed time in that hour runs once", once, 0, "next 2026-11-02 06:30 UTC");
		const programAnswer skipped = cronOf(test, "2026-03-08 05:00 UTC", NEW_YORK + "30 2 * * * echo a\n");
		test.answers("a job at a time that is skipped runs at the change", skipped, 0, "next 2026-03-08 07:00 UTC");
	}

	void dayFields(testCase& test) {
		const std::string monday = "2026-12-01 00:30";
		for(const std::string& days : Strings{"1-31 * 1", "13 * 0-6"}) {
			const programAnswer run = cronOf(test, monday, "0 0 " + days + " echo a\n");
			test.check("cron names no single day for " + days + ", which runs every day", run.exit == 0
				&& run.says("next 2026-12-02 00:00 UTC") && !run.says("Monday") && !run.says("13th"), run.all());
		}
		const programAnswer longName = cronOf(test, monday, "0 0 * * monkey echo a\n0 0 * marvellous * echo b\n"
			"0 0 * mar tue echo c\n");
		test.check("cron takes the names of three letters alone", longName.says("cannot read the field 'monkey'")
			&& longName.says("cannot read the field 'marvellous'")
			&& longName.says("on Tuesday in March"), longName.all());
	}

	void closedFolder(testCase& test) {
		if(::getuid() == 0) return;
		test.write("etc/cron.daily/job", "#!/bin/sh\n");
		test.makeFolder("etc/cron.hourly", 0);
		const programAnswer run = test.ft({"cron", "--root", test.folder()});
		test.check("cron says that it could not read a cron.hourly", run.says("etc/cron.hourly"), run.all());
	}

	void longFiles(testCase& test) {
		const programAnswer run = cronOf(test, "2026-12-01 00:30", NEW_YORK + text::repeat("* * * * * x\n", 2500));
		test.same("cron reads 2,500 entries", run.exit, 0);
		test.inTime("quickly", run, 5);
	}

	const testGroup GROUP("defects", {{"cron as the clock changes", clockChanges}, {"cron day fields", dayFields},
		{"cron of a closed cron.hourly", closedFolder}, {"cron of a long file", longFiles}});
}
