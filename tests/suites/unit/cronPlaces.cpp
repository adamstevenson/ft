// Where ft cron finds crontabs on the systems that differ, and which lines and files it says cron skips.
#include "testCase.h"

#include <unistd.h>

namespace {
	const std::string ENTRY = "0 3 * * * root /usr/bin/backup\n";
	const std::string OWN_ENTRY = "0 4 * * * /usr/bin/report\n";

	programAnswer machine(const testCase& test) {
		return test.ft({"cron", "--root", test.folder()});
	}

	void dottedNames(testCase& test) {
		test.write("etc/cron.d/backup.cron", ENTRY);
		const programAnswer run = machine(test);
		test.check("cron lists a file in cron.d whose name only Debian's cron refuses", run.exit == 0
			&& run.says("/etc/cron.d/backup.cron:1 (root) 0 3 * * *: at 03:00 every day"), run.all());
		test.check("and says who skips it", run.says("note: Debian's cron skips ")
			&& run.says("/etc/cron.d/backup.cron, as its name holds more than letters, digits, - and _; "
				"cronie runs it"),
			run.all());
	}

	void leftovers(testCase& test) {
		for(const std::string name : {".hidden", "#draft", "job~", "job.rpmsave", "job.rpmorig", "job.rpmnew",
			"job.dpkg-old"}) {
			test.write("etc/cron.d/" + name, ENTRY);
		}
		const programAnswer run = machine(test);
		test.check("cron leaves out the names that every cron skips", run.exit == 2 && !run.says("Debian"), run.all());
	}

	void tabsFolder(testCase& test) {
		test.write("var/spool/cron/tabs/alice", OWN_ENTRY);
		const programAnswer run = machine(test);
		test.check("cron reads the crontabs of openSUSE's users", run.exit == 0 && run.says("(alice)")
			&& !run.says("cron/crontabs"), run.all());
	}

	void closedTabsFolder(testCase& test) {
		if(::getuid() == 0) return;
		test.makeFolder("var/spool/cron");
		test.makeFolder("var/spool/cron/tabs", 0);
		const programAnswer run = machine(test);
		test.check("and says when it may not", run.says("could not read: ")
			&& run.says("var/spool/cron/tabs (Permission denied"), run.all());
	}

	void plainSpool(testCase& test) {
		test.write("var/spool/cron/bob", OWN_ENTRY);
		const programAnswer run = machine(test);
		test.check("cron reads the crontabs of Red Hat's users", run.exit == 0 && run.says("(bob)")
			&& !run.says("cron/crontabs"), run.all());
	}

	void notAFile(testCase& test) {
		test.makeFolder("cron.daily");
		test.answers("a folder is named as one", test.ft({"cron", "cron.daily"}), 1,
			"this is a folder, and a file is needed: cron.daily");
		test.answers("a missing file is missing", test.ft({"cron", "none.cron"}), 1, "no such file: none.cron");
		if(::getuid() == 0) return;
		test.makeFolder("closed", 0);
		test.answers("a file in a closed folder may exist", test.ft({"cron", "closed/a.cron"}), 1,
			"cannot read closed/a.cron: Permission denied");
	}

	programAnswer fromTen(const testCase& test, const std::string& lines) {
		return test.ft({"cron", "--from", "2026-12-25T10:00Z", "--stdin"}, {.input = lines});
	}

	void twoZones(testCase& test) {
		const std::string noon = "0 12 * * * /bin/a\n";
		for(const std::string zones : {"CRON_TZ=UTC\nTZ=America/New_York\n", "TZ=America/New_York\nCRON_TZ=UTC\n"}) {
			const programAnswer run = fromTen(test, zones + noon);
			test.check("CRON_TZ sets the zone of a schedule whatever TZ says", run.says("next 2026-12-25 12:00 UTC"),
				zones + run.all());
		}
		test.check("an unknown CRON_TZ is told of, though TZ names a zone",
			fromTen(test, "CRON_TZ=No/Where\nTZ=America/New_York\n" + noon).says("names no known zone"));
	}

	void nicknames(testCase& test) {
		const programAnswer run = fromTen(test, "@Daily /bin/b\n@REBOOT /bin/c\n@fortnightly /bin/d\n");
		test.check("a nickname in capitals is none to cron", run.says("'@Daily' is no nickname to cron, which takes "
			"@daily in lower case only; cron skips this line"), run.all());
		test.check("@reboot is no exception", run.says("which takes @reboot in lower case only"), run.all());
		test.check("a word that is no nickname in any case is called so",
			run.says("'@fortnightly' is neither five fields nor an @nickname"), run.all());
		test.check("names of months and days are read in any case",
			fromTen(test, "0 1 * JAN Mon /bin/e\n").says("at 01:00 on Monday in January"));
	}

	const testGroup GROUP("unit", {{"cron files with a dot", dottedNames}, {"cron leftovers", leftovers},
		{"cron spool of openSUSE", tabsFolder}, {"cron spool that is closed", closedTabsFolder},
		{"cron spool of Red Hat", plainSpool}, {"cron of no file", notAFile}, {"cron with two zones", twoZones},
		{"cron nicknames", nicknames}});
}
