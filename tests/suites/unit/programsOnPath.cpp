// How ft whoami looks for the programs it is given, and which version ft sys takes from what a program prints.
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	// The programs in the folder "own" come first on PATH.
	programAnswer withOwnPrograms(const testCase& test, const Strings& arguments) {
		const std::string path = test.pathOf("own") + ":/usr/bin:/bin";
		return test.ft(arguments, {.environment = testEnvironment::with({{"PATH", path}})});
	}

	void writeProgram(testCase& test, const std::string& name, const std::string& printed) {
		test.write("own/" + name, "#!/bin/sh\ncat <<'END'\n" + printed + "END\n", 0755);
	}

	void severalInOneText(testCase& test) {
		writeProgram(test, "first", "");
		writeProgram(test, "second", "");
		writeProgram(test, "two words", "");
		const std::string both = "on PATH: first " + test.pathOf("own/first")
			+ ", second " + test.pathOf("own/second") + "\n";
		for(const std::string given : {"first,second", "first second", "first, second"}) {
			const programAnswer run = withOwnPrograms(test, {"whoami", given});
			test.check("whoami finds each program of '" + given + "'", run.says(both) && !run.says("missing:"),
				run.all());
		}
		const programAnswer whole = withOwnPrograms(test, {"whoami", "two words"});
		test.check("a program whose name holds a blank is found by it",
			whole.says("on PATH: two words " + test.pathOf("own/two words") + "\n"), whole.all());
	}

	void versionBelowWarning(testCase& test) {
		writeProgram(test, "php", "Warning: PHP Startup: Unable to load dynamic library '/usr/lib/php/8.1/redis.so'\n"
			"PHP 8.5.12 (cli) (built: Oct  1 2026 10:00:00) (NTS)\n");
		writeProgram(test, "node", "(node:12) Warning: read from /opt/9.9/x\nv24.22.2\n");
		writeProgram(test, "git", "warning: /etc/7.7/config\ngit version 2.47.3\n");
		writeProgram(test, "mysql", "/opt/5.5/bin/mysql  Ver 8.0.45-0ubuntu0.24.04.1 for Linux on x86_64 ((Ubuntu))\n");
		const programAnswer run = withOwnPrograms(test, {"sys"});
		test.check("sys takes a version from the line in which the program names it",
			run.says("php 8.5.12, node 24.22.2, git 2.47.3, mysql 8.0.45-0ubuntu0.24.04.1\n"), run.all());
	}

	void versionInOtherWords(testCase& test) {
		writeProgram(test, "mysql", "mysql from 11.4.2-MariaDB, client 15.2 for debian-linux-gnu (x86_64)\n");
		writeProgram(test, "php", "HipHop VM 4.172.1 (rel)\n");
		const programAnswer run = withOwnPrograms(test, {"sys"});
		test.check("and the first one there is when no line does", run.says("php 4.172.1")
			&& run.says("mysql 11.4.2-MariaDB"), run.all());
	}

	const testGroup GROUP("unit", {{"whoami of a list in one text", severalInOneText},
		{"sys version below a warning", versionBelowWarning}, {"sys version in other words", versionInOtherWords}});
}
