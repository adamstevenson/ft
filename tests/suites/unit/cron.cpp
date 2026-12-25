// ft cron: the entries of a machine or of a given crontab, their schedules in words, and when each runs next.
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <unistd.h>

namespace {
	const std::string NEW_YORK = "America/New_York";

	void writeMachine(testCase& test) {
		test.write("etc/crontab", "SHELL=/bin/sh\n# m h dom mon dow user command\n*/5 * * * * root /usr/bin/thing --often\n"
			"30 3 * * 1-5 backup /opt/backup.sh\n");
		test.write("etc/cron.d/nightly", "CRON_TZ=America/New_York\n0 9 * * * www-data php /srv/report.php\n"
			"@reboot root /usr/local/bin/warm-cache\n");
		test.write("etc/cron.daily/logrotate", "#!/bin/sh\n");
		test.write("var/spool/cron/crontabs/someone", "15 * * * * /home/someone/hourly.sh\n");
	}

	long long nextNineInNewYork() {
		const long long now = wallClock::now();
		const wallClock::moment today = wallClock::at(now, NEW_YORK);
		const long long nine = wallClock::epochOf(today.year, today.month, today.day, 9, 0, 0, NEW_YORK);
		if(nine > now) return nine;
		return wallClock::epochOf(today.year, today.month, today.day + 1, 9, 0, 0, NEW_YORK);
	}

	void machine(testCase& test) {
		writeMachine(test);
		const programAnswer run = test.ft({"cron", "--root", test.folder()});
		test.check("cron counts the entries and files in a sentence first", run.exit == 0
			&& text::startsWith(run.output, "5 cron entries in 3 files"), run.all());
		test.check("cron puts each schedule in words", run.says("every 5 minutes") && run.says("at 03:30 on Monday to Friday")
			&& run.says("every hour at :15") && run.says("at boot"), run.output);
		const long long nine = nextNineInNewYork();
		test.check("cron gives the next run in UTC and the user's own zone, honoring CRON_TZ",
			run.says("next " + wallClock::format("Y-m-d H:i", nine, "UTC") + " UTC = "
				+ wallClock::format("Y-m-d H:i T", nine, NEW_YORK)), run.output);
		test.check("cron names the user and clips nothing short", run.says("(www-data)") && run.says("php /srv/report.php")
			&& run.says("(someone)"), run.output);
		test.check("cron lists the scripts in the cron.daily folders", run.says("cron.daily: logrotate"), run.output);
		const programAnswer empty = test.ft({"cron", "--root", test.newFolder()});
		test.check("cron exits 2 when no file holds an entry", empty.exit == 2
			&& text::startsWith(empty.output, "no cron entries"), empty.all());
	}

	void unreadable(testCase& test) {
		if(::getuid() == 0) return;
		writeMachine(test);
		test.makeFolder("var/spool/cron/crontabs", 0);
		const programAnswer run = test.ft({"cron", "--root", test.folder()});
		test.check("cron says plainly which places it could not read",
			regex::matches("~could not read: \\S*var/spool/cron/crontabs~", run.output)
			&& text::startsWith(run.output, "4 cron entries"), run.all());
	}

	// Any crontab at any instant: the 13th and Friday are both restricted, so cron runs on either; the
	// first after Monday 2 August 2027 is Friday the 6th, at 09:00 New York time (EDT, UTC-4).
	void givenFile(testCase& test) {
		test.write("given.cron", "# nightly jobs\n# 0 1 * * * /usr/bin/commented-out\nCRON_TZ=America/New_York\n"
			"0 9 13 * 5 /usr/bin/report\n");
		const programAnswer run = test.ft({"cron", "--from", "2027-08-02T00:00Z", "given.cron"});
		test.check("cron reads a given crontab from a given instant, under its CRON_TZ", run.exit == 0
			&& text::startsWith(run.output, "1 cron entry in 1 file")
			&& run.says("next 2027-08-06 13:00 UTC = 2027-08-06 09:00 EDT"), run.all());
		test.check("cron says a restricted day and weekday run on either", run.says("at 09:00 on the 13th or on Friday"),
			run.output);
		test.check("cron ignores a commented line and says how it read the file", !run.says("commented-out")
			&& run.says("note: read as ") && run.says("own crontab: no user field"), run.output);
	}

	void givenText(testCase& test) {
		const Strings reading = {"cron", "--from", "2027-08-02 00:00", "--stdin"};
		const programAnswer system = test.ft(reading, {.input = "TZ=Europe/London\n30 6 * * 1-5 root /bin/backup\n"});
		test.check("cron reads crontab text from stdin, with a user field and a TZ line", system.exit == 0
			&& system.says("(root) 30 6 * * 1-5: at 06:30 on Monday to Friday") && system.says("next 2027-08-02 05:30 UTC")
			&& system.says("note: read as a system crontab"), system.all());
		const programAnswer steps = test.ft(reading,
			{.input = "*/90 * * * * a\n*/45 * * * * b\n0 */5 * * * c\n*/20 * * * * d\n0,1,2 */12 * * * e\n"});
		test.check("cron calls a step even only when it divides the hour or the day", steps.exit == 0
			&& steps.says("*/90 * * * *: every hour at :00") && steps.says("*/45 * * * *: every hour at :00, :45")
			&& steps.says("0 */5 * * *: at minute 0 of hour 0, 5, 10, 15, 20 every day")
			&& steps.says("*/20 * * * *: every 20 minutes") && steps.says("0,1,2 */12 * * *: every 12 hours at :00, :01, :02"),
			steps.all());
		const programAnswer monthly = test.ft(reading, {.input = "0 0 1 * * /bin/monthly\n"});
		test.check("cron with only the day of the month restricted runs on that day alone", monthly.exit == 0
			&& monthly.says("at 00:00 on the 1st") && monthly.says("next 2027-09-01 00:00 UTC"), monthly.all());
	}

	// TZ may hold a rule as POSIX writes one, or the path of a zone's file, as well as a name.
	void machineZones(testCase& test) {
		const auto nightly = [&test](const std::string& zone) {
			return test.ft({"cron", "--from", "2026-07-01T00:00Z", "--stdin"}, {.input = "0 3 * * * /bin/nightly\n",
				.environment = testEnvironment::with({{"TZ", zone}, {"FT_ZONE", std::nullopt}})});
		};
		const std::string rule = "EST5EDT,M3.2.0,M11.1.0";
		const programAnswer ruled = nightly(rule);
		test.check("cron reads schedules in a machine's zone that is a POSIX rule, and names it",
			ruled.says("schedules read in " + rule + ", the machine's zone") && ruled.says("next 2026-07-01 07:00 UTC"),
			ruled.all());
		const programAnswer filed = nightly("/usr/share/zoneinfo/Europe/Paris");
		test.check("and in one given as the path of its file", filed.says("next 2026-07-01 01:00 UTC"), filed.all());
	}

	void ruleInCrontab(testCase& test) {
		const programAnswer run = test.ft({"cron", "--from", "2026-07-01T00:00Z", "--stdin"},
			{.input = "CRON_TZ=EST5EDT,M3.2.0,M11.1.0\n0 3 * * * /bin/nightly\n"});
		test.check("cron reads schedules in a CRON_TZ that is a POSIX rule", run.says("next 2026-07-01 07:00 UTC"),
			run.all());
	}

	void unknownZone(testCase& test) {
		const programAnswer run = test.ft({"cron", "--from", "2026-07-01T00:00Z", "--stdin"},
			{.input = "CRON_TZ=Europe/Londn\n0 3 * * * /bin/nightly\n"});
		test.check("cron says when it takes UTC for a CRON_TZ that is no zone",
			run.says("(in 3h00m; its CRON_TZ or TZ line names no known zone, so it is read in UTC)"), run.all());
	}

	const testGroup GROUP("unit", {{"cron of a machine", machine}, {"cron of a closed folder", unreadable},
		{"cron of a given file", givenFile}, {"cron of a given text", givenText},
		{"cron in the machine's zone", machineZones}, {"cron in a zone given as a rule", ruleInCrontab},
		{"cron in a zone nobody knows", unknownZone}});
}
