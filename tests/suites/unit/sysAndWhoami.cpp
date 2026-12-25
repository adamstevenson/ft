// ft sys and ft whoami: the machine and the user in a few lines.
#include "process.h"
#include "regex.h"
#include "testCase.h"

#include <pwd.h>
#include <sys/utsname.h>
#include <unistd.h>

namespace {
	// "php 8.5.0", or nothing on a machine without php.
	std::string phpAndVersion() {
		if(process::find("php").empty()) return "";
		return "php " + programAnswer::of({"php", "-r", "echo PHP_VERSION;"}).output;
	}

	void sys(testCase& test) {
		struct utsname machine = {};
		::uname(&machine);
		const programAnswer run = test.ft({"sys"});
		test.check("sys summarises the machine in a few lines", run.exit == 0
			&& run.says(std::string("kernel ") + machine.release)
			&& regex::matches("~^CPU: \\d+ x ~m", run.output) && regex::matches("~^load \\S+ \\S+ \\S+ ~m", run.output)
			&& regex::matches("~^memory: ~m", run.output) && regex::matches("~^up \\S+~m", run.output)
			&& regex::matches("~^disk /: \\S+ free of \\S+~m", run.output) && run.says(phpAndVersion())
			&& text::countOf(run.output, "\n") <= 10, run.all());
	}

	void whoami(testCase& test) {
		const struct passwd* user = ::getpwuid(::geteuid());
		const programAnswer run = test.ft({"whoami"});
		test.check("whoami names the user, ids, home, shell and umask", run.exit == 0
			&& text::startsWith(run.output, std::string(user->pw_name) + ": uid " + std::to_string(user->pw_uid) + ", gid "
				+ std::to_string(user->pw_gid)) && run.says(std::string("home ") + user->pw_dir)
			&& regex::matches("~umask 0[0-7]{3} \\(new files [rwx-]{9}, folders [rwx-]{9}\\)~", run.output), run.all());
		test.check("whoami says whether sudo works without a password", regex::matches("~^sudo: ~m", run.output), run.output);
		const std::string missing = "no-such-tool-" + std::to_string(::getpid());
		const programAnswer tools = test.ft({"whoami", "sh", missing});
		test.check("whoami says where each tool asked for is, and which are missing",
			regex::matches("~^on PATH: sh /\\S+sh~m", tools.output) && tools.says("missing: " + missing), tools.output);
	}

	const testGroup GROUP("unit", {{"sys", sys}, {"whoami", whoami}});
}
