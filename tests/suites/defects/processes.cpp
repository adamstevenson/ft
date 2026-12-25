// Processes as ft ps, env and show tell of them: found, folded into rows, and their secrets masked.
#include "files.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <unistd.h>

namespace {
	std::string commandLineOf(const std::string& pid) {
		return text::trim(text::replace(std::string(1, '\0'), " ", files::read("/proc/" + pid + "/cmdline").value_or("")));
	}

	// How many children of a program run this command line.
	int childrenRunning(const startedProgram& parent, const std::string& commandLine) {
		const std::string mainThread = "/proc/" + parent.pidText() + "/task/" + parent.pidText();
		int running = 0;
		for(const std::string& child : text::split(" ", files::read(mainThread + "/children").value_or(""))) {
			if(!child.empty() && commandLineOf(child) == commandLine) running++;
		}
		return running;
	}

	// A sleep with this environment and nothing else in it, or in this folder.
	startedProgram sleeping(const startOptions& options) {
		startedProgram started({"/bin/sleep", "30"}, options);
		waitFor([&started]() { return commandLineOf(started.pidText()) == "/bin/sleep 30"; });
		return started;
	}

	void foundByPattern(testCase& test) {
		const std::string marker = "ft-ps-cwd-" + std::to_string(::getpid());
		const std::string folder = test.newFolder() + "/" + marker;
		test.makeFolder(folder);
		const startedProgram byFolder = sleeping({.folder = folder});
		const startedProgram byArguments = startedProgram::sleeper({folder});
		const programAnswer found = test.ft({"ps", "--pattern", marker});
		test.check("ps pattern finds a process by its working directory and one by its arguments, labelling each",
			found.exit == 0 && text::startsWith(found.output, "2 processes matching")
				&& found.says("(1 by argv, 1 by working directory)")
				&& regex::matches("~^\\s*" + byFolder.pidText() + "\\s.*sleep 30  \\[matched cwd "
					+ regex::quoted(folder) + "\\]$~m", found.output)
				&& regex::matches("~^\\s*" + byArguments.pidText() + "\\s.*\\[matched argv\\]$~m", found.output), found.all());
	}

	// 45 older processes of other command lines fill the 40 rows a listing shows by themselves.
	void crowdedListing(testCase& test) {
		const startedProgram crowd({"/bin/sh", "-c",
			"for i in $(seq 45); do sleep 31.$i & done; for i in $(seq 120); do sleep 30 & done; wait"});
		waitFor([&crowd]() { return childrenRunning(crowd, "sleep 30") >= 120; }, 20);
		const programAnswer listed = test.ft({"ps"});
		const auto sleepers = regex::first(
			"~sleep 30  \\[\\+(\\d+) alike: pids \\d+ \\d+ \\d+ \\d+ \\d+ \\d+ \\.\\.\\. \\d+\\]$~m", listed.output);
		test.check("ps with no pattern over 120 sleepers folds them into one row that counts and names the rest",
			listed.exit == 0 && regex::count("~^\\s*\\d+\\s+\\d+\\s~m", listed.output) <= 40 && sleepers
				&& text::toInteger((*sleepers)[1]) >= 119, listed.all());
		const Json record = test.ft({"--records", "ps"}).json();
		test.check("ps hands on every folded process in its records",
			record.isObject() && text::countOf(record["data"].text(), "sleep 30") >= 120);
		const programAnswer limited = test.ft({"ps", "--limit", "1"});
		test.check("ps past its limit counts the rest by command name and says how to narrow it", limited.exit == 0
			&& regex::matches("~^note: all \\d+ by command: ~m", limited.output)
			&& limited.says("pattern=\"...\" lists only the ones you want, or limit=N shows more"), limited.all());
		test.check("ps past its limit says which processes it left out, and keeps the largest folded row",
			regex::matches("~^note: \\d+ more not shown \\(.*\\bsleep \\d+.*\\); pattern=~m", limited.output)
				&& regex::matches("~sleep 30  \\[\\+\\d+ alike: ~", limited.output), limited.all());
	}

	bool hasFamilyRow(const programAnswer& listed, const startedProgram& parent) {
		return regex::matches("~^\\s*\\d+\\s+" + parent.pidText() + "\\s.*sleep 37  \\[\\+2 alike: ~m", listed.output);
	}

	// Three children of each of two parents run one command line: two rows, each under its own parent, since one row
	// under the first parent would hide the others from a count of a process's descendants.
	void foldedByParent(testCase& test) {
		const Strings family = {"/bin/sh", "-c", "for i in 1 2 3; do sleep 37 & done; wait"};
		const startedProgram first(family);
		const startedProgram second(family);
		waitFor([&]() { return childrenRunning(first, "sleep 37") >= 3 && childrenRunning(second, "sleep 37") >= 3; }, 10);
		const programAnswer listed = test.ft({"ps", "--pattern", "sleep 37"});
		test.check("ps folds alike processes only under one parent, so each row's PARENT is every one's parent",
			listed.exit == 0 && hasFamilyRow(listed, first) && hasFamilyRow(listed, second), listed.all());
	}

	// A masked value says what kind of value it hides, never the value.
	void maskedKinds(testCase& test) {
		const std::string liveKey = "sk_live_" + text::repeat("a1B2", 6);
		const startedProgram program = sleeping({.environment = Strings{"PATH=/usr/bin:/bin", "PAYMENT_KEY=" + liveKey,
			"DB_PASSWORD=changeme", "API_TOKEN=${VAULT:db/pass}"}});
		const programAnswer variables = test.ft({"env", "--pid", program.pidText()});
		test.check("env labels a live key, a placeholder and a reference differently and never prints the key",
			variables.exit == 0 && variables.says("PAYMENT_KEY=[masked, 32 chars, looks like a Stripe secret key (sk_live_)]")
				&& variables.says("DB_PASSWORD=[placeholder: changeme]")
				&& variables.says("API_TOKEN=[reference: ${VAULT:db/pass}]") && !variables.says(liveKey), variables.all());
		const programAnswer shown = test.ft({"show", "/proc/" + program.pidText() + "/environ"});
		test.check("show of /proc/<pid>/environ prints one variable per line, masked as env masks them", shown.exit == 0
			&& shown.says("lines 1-4 of 4") && regex::matches("~^\\d:PAYMENT_KEY=\\[masked, 32 chars~m", shown.output)
			&& regex::matches("~^\\d:PATH=/usr/bin:/bin$~m", shown.output) && !shown.says(liveKey), shown.all());
		const programAnswer arguments = test.ft({"show", "/proc/" + program.pidText() + "/cmdline"});
		test.check("show of /proc/<pid>/cmdline prints one argument per line", arguments.exit == 0
			&& arguments.says("1:/bin/sleep\n2:30\n"), arguments.all());
	}

	void maskedPasswords(testCase& test) {
		const startedProgram program = sleeping({.environment = Strings{"REDIS_URL=redis://:hunter2pw@localhost:6379/0",
			"SLASHED=see postgres://u:hunter2/pw@h/d", "MYSQL_PWD=hunter2", "dbpwd=hunter2", "PWD=/srv/app", "OLDPWD=/srv/old",
			"REGISTRY=https://host:8080/@scope/name", "SITE=https://user@host/a:b", "DB_PASS=mastodon",
			"APP_PASS=MasTodonAppPwd", "OLD_PASS=Unsampledpw", "NEW_PASS=your_password", "API_KEY=sk_live_xxxxxxxx"}});
		const std::vector<Strings> commands = {{"env", "--pid", program.pidText()},
			{"show", "/proc/" + program.pidText() + "/environ"}};
		for(const Strings& command : commands) {
			const std::string& name = command[0];
			const programAnswer told = test.ft(command);
			test.check(name + " masks a URL's password without a user or with a slash, and a PWD variable that is no folder",
				told.exit == 0 && !told.says("hunter2")
					&& told.says("REDIS_URL=[masked, 35 chars, a URL with a password (redis://)]")
					&& told.says("SLASHED=[masked, 31 chars, a URL with a password (postgres://)]"), told.all());
			test.check(name + " masks a password that only contains the letters of a placeholder", told.exit == 0
				&& told.says("DB_PASS=[masked, 8 chars]") && told.says("APP_PASS=[masked, 14 chars]")
				&& told.says("OLD_PASS=[masked, 11 chars]"), told.all());
			test.check(name + " still names a placeholder", told.says("NEW_PASS=[placeholder: your_password]")
				&& told.says("API_KEY=[placeholder: sk_live_xxxxxxxx]"), told.all());
			test.check(name + " shows the shell's folders and a URL without a password",
				regex::matches("~^(\\d+:)?PWD=/srv/app$~m", told.output) && told.says("OLDPWD=/srv/old")
					&& told.says("REGISTRY=https://host:8080/@scope/name") && told.says("SITE=https://user@host/a:b"), told.output);
		}
	}

	void wholeEnvironment(testCase& test) {
		for(int number = 0; number < 40; number++) {
			const std::string name = std::to_string(number);
			testEnvironment::set("WHOLE_" + name, text::repeat("value " + name + " ", 5));
		}
		const std::string counting = "import os, sys\n"
			"whole = sum(os.environ.get('WHOLE_%d' % n) == ('value %d ' % n) * 5 for n in range(40))\n"
			"print(whole, 'whole variables, home', os.environ.get('HOME'))\n"
			"sys.exit(3)\n";
		const programAnswer ran = test.ft({"test", "python3", "-c", counting});
		test.check("ft test hands on every variable as it is",
			ran.says("40 whole variables, home " + process::environmentValue("HOME") + "\n"), ran.all());
	}

	const testGroup GROUP("defects", {{"ps by a pattern", foundByPattern},
		{"ps of a crowd", crowdedListing, company::none}, {"ps folds by parent", foldedByParent},
		{"kinds of masked values", maskedKinds}, {"masked passwords", maskedPasswords},
		{"a whole environment", wholeEnvironment}});
}
