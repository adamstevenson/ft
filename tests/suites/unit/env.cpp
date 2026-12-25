// ft env: another process's variables, secrets masked, and two processes compared.
#include "process.h"
#include "regex.h"
#include "sessionFake.h"
#include "startedProgram.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	const std::string TOKEN = "eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxIn0.c2lnbmF0dXJlX2FiYw";

	// A process with PATH and these variables alone.
	startedProgram withVariables(Strings variables) {
		variables.insert(variables.begin(), "PATH=" + process::environmentValue("PATH"));
		return startedProgram::sleeper({"ft-env"}, {.environment = variables});
	}

	startedProgram firstProcess() {
		return withVariables({"PLAIN=hello", "API_TOKEN=abcd1234secretvalue", "JWT_LIKE_VALUE=" + TOKEN, "GONE=bye"});
	}

	void listing(testCase& test) {
		const startedProgram first = firstProcess();
		const programAnswer run = test.ft({"env", "--pid", first.pidText()});
		test.check("env prints a process's variables sorted by name, counting them and the masked ones", run.exit == 0
			&& text::startsWith(run.output, "environment of pid " + first.pidText()) && run.says("5 variables, 2 masked")
			&& run.says("\nPLAIN=hello\n") && run.output.find("GONE=bye") < run.output.find("PLAIN=hello"), run.all());
		test.check("env masks a secret-looking name and a token-shaped value", !run.says("abcd1234") && !run.says("eyJhbGci")
			&& run.says("API_TOKEN=[masked, 19 chars]") && run.says("JWT_LIKE_VALUE=[masked"), run.output);
		test.check("a short env listing gets no compare note", !run.says("compare=<pid>"), run.output);
		const programAnswer matching = test.ft({"env", "--pid", first.pidText(), "--pattern", "^PL"});
		test.check("env --pattern keeps only the matching names", matching.exit == 0 && matching.says("PLAIN=hello")
			&& !matching.says("GONE"), matching.output);
	}

	void longListing(testCase& test) {
		Strings settings;
		for(int number = 1; number <= 14; number++) {
			settings.push_back("APP_SETTING_" + std::to_string(number) + "=value" + std::to_string(number));
		}
		const startedProgram configured = withVariables(settings);
		const programAnswer whole = test.ft({"env", "--pid", configured.pidText()});
		test.check("a long env listing names compare= for setting it beside another process", whole.exit == 0
			&& whole.says("compare=<pid> prints only the variables that differ in value or that one of the two lacks"),
			whole.all());
		const programAnswer cut = test.ft({"env", "--pid", configured.pidText(), "--pattern", "^APP_SETTING_1$"});
		test.check("an env listing cut short by a pattern gets no compare note", cut.exit == 0 && !cut.says("compare=<pid>"),
			cut.all());
	}

	void pathsWithin(testCase& test) {
		const std::string inside = test.pathOf("tree/var/spool");
		const startedProgram placed = withVariables({"PWD=" + inside, "ELSEWHERE=/opt/other"});
		const programAnswer run = test.ft({"--relative-to", test.folder(), "env", "--pid", placed.pidText()},
			{.folder = "/"});
		test.check("env gives a path inside the folder shown from in that form too, beside the raw value", run.exit == 0
			&& run.says("\nPWD=" + inside + "  (tree/var/spool here)\n") && run.says("\nELSEWHERE=/opt/other\n"), run.all());
	}

	void compared(testCase& test) {
		const startedProgram first = firstProcess();
		const startedProgram second = withVariables({"PLAIN=world", "API_TOKEN=abcd1234secretvalue2",
			"JWT_LIKE_VALUE=" + TOKEN, "ADDED=yes"});
		const programAnswer run = test.ft({"env", "--pid", first.pidText(), "--compare", second.pidText()});
		test.check("env --compare prints only the differences, masked the same way", run.exit == 0
			&& run.says("1 added, 1 removed, 2 changed, 2 the same") && run.says("\n+ ADDED=yes\n") && run.says("\n- GONE=bye\n")
			&& run.says("~ PLAIN=hello → world") && run.says("~ API_TOKEN=[masked, 19 chars] → [masked, 20 chars]")
			&& !run.says("abcd"), run.all());
		const programAnswer itself = test.ft({"env", "--pid", first.pidText(), "--compare", first.pidText()});
		test.check("env --compare of a process with itself exits 2 saying they are the same", itself.exit == 2
			&& itself.says("the same"), itself.all());
	}

	void withoutAny(testCase& test) {
		const startedProgram bare = startedProgram::sleeper({"ft-env"}, {.environment = Strings()});
		const programAnswer empty = test.ft({"env", "--pid", bare.pidText()});
		test.check("env of a process without variables says its environment is empty", empty.exit == 2
			&& empty.says("has an empty environment"), empty.all());
		const programAnswer gone = test.ft({"env", "--pid", "4194000"});
		test.check("env of a pid that is not running exits 2", gone.exit == 2 && gone.says("no process with pid 4194000"),
			gone.all());
	}

	void ofSession(testCase& test) {
		const fakeSession session = fakeSession::running(test, "ft-env-session-" + std::to_string(::getpid()),
			{"env", "--pattern", "FAKE_SESSION"});
		test.check("env defaults to the session's top process", session.exit == 0
			&& text::contains(session.output, "FAKE_SESSION_MARK=yes") && text::contains(session.output, "pid " + session.root),
			session.report);
	}

	const testGroup GROUP("unit", {{"env of a process", listing}, {"env with many variables", longListing},
		{"env of paths", pathsWithin}, {"env compared", compared}, {"env without variables", withoutAny},
		{"env of the session", ofSession}});
}
