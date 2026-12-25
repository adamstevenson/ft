// Near-miss hints: ft's answer is right for the call made, but a nearby call would answer the task, and ft says so in
// one line. Each hint fires on the shape it is meant for and stays silent on a near but innocent one. Here those of
// reads: crontabs, credentials and epochs.
#include "regex.h"
#include "testCase.h"

namespace {
	const std::string SYSTEM_CRONTAB = R"(# /etc/crontab for the orchard hosts
SHELL=/bin/sh
PATH=/usr/local/bin:/usr/bin:/bin
CRON_TZ=America/New_York
# m  h  dom mon dow  user     command
*/20 *  *   *   *    orchard  /opt/orchard/bin/heartbeat
#0  6  *   *   *    orchard  /opt/orchard/bin/rotate-ledger --legacy
0   9  13  *   5    orchard  /opt/orchard/bin/rotate-ledger
30  4  *   *   1-5  orchard  /opt/orchard/bin/compact-index
)";
	const std::string BACKUP_ENTRY = "15 3 * * * orchard /opt/orchard/bin/backup\n";

	// cron runs an entry on the 13th and on every Friday where a reader sees Friday the 13th, which ft_cron knows.
	bool pointsAtCron(const programAnswer& answer, const std::string& file) {
		return text::isOneOf("ft_cron file=" + file
			+ " from=\"<time>\" gives each entry's next run (cron ORs day-of-month with day-of-week)", answer.notes());
	}

	void shownCrontabs(testCase& test) {
		test.write("ops/crontab", SYSTEM_CRONTAB);
		test.write("etc/cron.d/backup", BACKUP_ENTRY);
		test.write("deploy/jobs.txt", "CRON_TZ=UTC\n15 3 * * * /usr/bin/backup --full\n");
		test.write("deploy/env.sh", "SHELL=/bin/bash\nPATH=/usr/bin\nfor i in 1 2 3 4 5; do echo $i; done\n");
		test.write("deploy/README.md",
			"Edit the schedule with crontab -e, then check it.\n0 9 13 * 5 is the ledger rotation.\n");
		const programAnswer crontab = test.ft({"show", "ops/crontab"});
		test.check("show of a file named crontab points at ft_cron with the file and the OR rule", crontab.exit == 0
			&& pointsAtCron(crontab, "ops/crontab"), crontab.all());
		const programAnswer inFolder = test.ft({"show", "etc/cron.d/backup"});
		test.check("show of a file in a cron.d folder points at ft_cron", inFolder.exit == 0
			&& pointsAtCron(inFolder, "etc/cron.d/backup"), inFolder.all());
		const programAnswer byContent = test.ft({"show", "deploy/jobs.txt"});
		test.check("show of a file holding a CRON_TZ line and a cron entry points at ft_cron", byContent.exit == 0
			&& byContent.says("note: ft_cron file=deploy/jobs.txt from=\"<time>\""), byContent.all());
		const programAnswer script = test.ft({"show", "deploy/env.sh"});
		test.check("show of a shell script with a SHELL line and no cron entry has no ft_cron note", script.exit == 0
			&& !script.says("ft_cron"), script.all());
		const programAnswer prose = test.ft({"show", "deploy/README.md"});
		test.check("show of a text that quotes a schedule has no ft_cron note", prose.exit == 0 && !prose.says("ft_cron"),
			prose.all());
	}

	void searchedCrontabs(testCase& test) {
		test.write("ops/crontab", SYSTEM_CRONTAB);
		test.write("deploy/README.md",
			"Edit the schedule with crontab -e, then check it.\n0 9 13 * 5 is the ledger rotation.\n");
		const programAnswer found = test.ft({"grep", "rotate-ledger", "ops/crontab"});
		test.check("grep that matched in a crontab points at ft_cron", found.exit == 0 && pointsAtCron(found, "ops/crontab"),
			found.all());
		const programAnswer elsewhere = test.ft({"grep", "ledger", "deploy/README.md"});
		test.check("grep in another file has no ft_cron note", elsewhere.exit == 0 && !elsewhere.says("ft_cron"),
			elsewhere.all());
		const programAnswer tail = test.ft({"tail", "ops/crontab"});
		test.check("tail of a crontab points at ft_cron", tail.exit == 0 && pointsAtCron(tail, "ops/crontab"), tail.all());
	}

	// The user orchard, no account here, stands after each schedule; read as a user's crontab, the commands would begin
	// with it.
	void crontabKinds(testCase& test) {
		test.write("ops/crontab", SYSTEM_CRONTAB);
		const programAnswer system = test.ft({"cron", "--from", "2027-08-01 00:00", "ops/crontab"});
		test.check("cron reads a file named crontab with a consistent user column as a system crontab", system.exit == 0
			&& system.says("note: read as a system crontab") && system.says(":8 (orchard) 0 9 13 * 5:")
			&& system.says(": /opt/orchard/bin/rotate-ledger") && !system.says("orchard  /opt"), system.all());
		test.check("cron gives the 13th-or-Friday entry its next run on Friday the 6th",
			regex::matches("~:8 \\(orchard\\)[^\\n]*\\n  next 2027-08-06 13:00 UTC~", system.output), system.output);
		test.write("etc/cron.d/backup", BACKUP_ENTRY);
		const programAnswer single = test.ft({"cron", "etc/cron.d/backup"});
		test.check("cron reads a cron.d file with one entry as a system crontab", single.exit == 0
			&& single.says("(orchard) 15 3 * * *") && single.says("note: read as a system crontab"), single.all());
		// Its sixth field has to be a program of this machine.
		test.write("deploy/mine", "*/5 * * * * sh /srv/app/tick.sh\n0 2 * * * sh /srv/app/nightly.sh\n");
		const programAnswer own = test.ft({"cron", "deploy/mine"});
		test.check("cron reads a crontab whose sixth field is a program on PATH as a user crontab", own.exit == 0
			&& own.says("own crontab: no user field") && own.says(": sh /srv/app/tick.sh"), own.all());
	}

	// A credential-shaped value, and who may read its file.
	void credentials(testCase& test) {
		test.write("web/env.js",
			"window.APP_ENV = {\n\tslackHook: \"xoxb-" + std::string(12, '0') + "-madeUpForThisTest\"\n};\n", 0640);
		test.write("web/open.js", "const key = 'AKIA" + std::string(16, 'A') + "';\n", 0644);
		test.write("web/plain.js", "const region = 'eu';\n");
		const programAnswer closed = test.ft({"show", "web/env.js"});
		test.check("show says on its header that a file holds a token-shaped value its mode keeps from others",
			closed.exit == 0 && text::contains(closed.verdict(),
				"; a value in it looks like a Slack token (xoxb-),"
				" and mode 640 lets owner and group read it, not others (owner read/write, group read, others"
				" nothing)"), closed.all());
		const programAnswer open = test.ft({"show", "web/open.js"});
		test.check("show says so when the mode lets others read the token-shaped value", open.exit == 0
			&& text::contains(open.verdict(), "looks like an AWS access key (AKIA)")
			&& text::contains(open.verdict(), "mode 644 lets owner, group and others read it ("), open.all());
		const programAnswer plain = test.ft({"show", "web/plain.js"});
		test.check("show says nothing of credentials for a file without one", plain.exit == 0
			&& !plain.says("a value in it looks like"), plain.all());
	}

	// An epoch with its unit is no span from now.
	void epochsWithUnits(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> epochs = {{"1795988833482ms UTC", "milliseconds"},
			{"1795988833s", "seconds"}, {"1795988833482000us", "microseconds"}, {"1795988833482000000ns", "nanoseconds"}};
		for(const auto& [given, unit] : epochs) {
			const programAnswer read = test.ft({"time", "--at", given});
			test.check("time reads " + given + " as epoch " + unit, read.exit == 0
				&& text::startsWith(read.output, "2026-11-29T21:47:13Z, epoch 1795988833")
				&& read.says("note: Read " + given + " as epoch " + unit + "."), read.all());
		}
		const programAnswer span = test.ft({"time", "--at", "1500ms"});
		test.check("time still reads a short count of milliseconds as a span from now", span.exit == 0
			&& !span.says("as epoch"), span.all());
	}

	const testGroup GROUP("hints", {{"crontabs shown", shownCrontabs}, {"crontabs searched", searchedCrontabs},
		{"kinds of crontabs", crontabKinds}, {"credentials in a file", credentials}, {"epochs with units", epochsWithUnits}});
}
