// Where codeloop looks for the program of --check: in the project, in which the tests run, and not in the folder it is
// started in. What is not there is refused before a model has cost anything.
#include "loopHome.h"
#include "sandbox.h"

namespace {
	// The options that leave the sandbox out, and none where the kernel has one.
	std::vector<Strings> sandboxChoices() {
		std::vector<Strings> choices = {{"--no-sandbox"}};
		if(sandbox::missing().empty()) choices.emplace_back();
		return choices;
	}

	// One turn, started beside the project.
	programAnswer runBeside(testCase& test, const loopHome& home, Strings options, const std::string& check) {
		home.plays({Json::object()});
		options.insert(options.end(), {"--folder", home.projectFolder(), "--turns", "1", "--check", check});
		return programAnswer::of(home.command(options), {.folder = test.pathOf(".")});
	}

	void aPathFromElsewhere(testCase& test) {
		const loopHome home(test);
		test.write("project/run.sh", "#!/bin/sh\nexit 3\n", 0755);
		test.write("mytests", "#!/bin/sh\nexit 0\n", 0755);
		for(const Strings& options : sandboxChoices()) {
			for(const std::string check : {"project/run.sh", "./mytests"}) {
				test.answers(check + " is not in the project", runBeside(test, home, options, check), 1,
					"--check " + check + " is no file in " + home.projectFolder() + " and no program on PATH");
			}
			test.answers("run.sh is", runBeside(test, home, options, "run.sh"), 1, "the tests fail: run.sh: exit 3");
		}
		test.same("claude was started for the last alone", home.messages().size(), sandboxChoices().size());
	}

	void aRelativeEntryOfThePath(testCase& test) {
		const loopHome home(test);
		test.write("bin/mytests", "#!/bin/sh\nexit 0\n", 0755);
		testEnvironment::set("PATH", "bin:" + process::environmentValue("PATH"));
		for(const Strings& options : sandboxChoices()) {
			test.answers("a program beside the project is not found", runBeside(test, home, options, "mytests"), 1,
				"no program on PATH");
		}
		test.write("project/bin/mytests", "#!/bin/sh\nexit 3\n", 0755);
		for(const Strings& options : sandboxChoices()) {
			test.answers("the one in the project is run", runBeside(test, home, options, "mytests"), 1,
				"the tests fail: mytests: exit 3");
		}
	}

	void aPathOutOfTheProject(testCase& test) {
		const loopHome home(test);
		test.write("shared/run.sh", "#!/bin/sh\npwd\nexit 0\n", 0755);
		test.answers("a path that leads out of the project is found from there",
			runBeside(test, home, {"--no-sandbox"}, "../shared/run.sh"), 0, "done, and the tests pass");
	}

	void aLineWithoutItsProgram(testCase& test) {
		const loopHome home(test);
		const std::vector<std::pair<std::string, std::string>> lines = {{"nosuchprogram test", "nosuchprogram"},
			{"CI=1 nosuchprogram test", "nosuchprogram"}, {"./nowhere.sh fast", "./nowhere.sh"},
			{"nosuchprogram && true", "nosuchprogram"}};
		for(const auto& [line, program] : lines) {
			test.answers(line, runBeside(test, home, {"--no-sandbox"}, line), 1,
				"codeloop: --check " + line + ": there is no program " + program);
		}
		test.same("claude was never started", test.read("log/arguments"), "");
	}

	// Only the shell can tell what some of them start.
	void linesOfAShell(testCase& test) {
		const loopHome home(test);
		test.write("project/run.sh", "#!/bin/sh\nexit 0\n", 0755);
		test.write("project/bin/mytests", "#!/bin/sh\nexit 0\n", 0755);
		for(const std::string line : {"cd bin && ./mytests", "if true; then exit 0; fi", "set -e; true", "[ 1 = 1 ]",
			"! false", "{ true; }", "(cd bin; true)", "TOOL=true; $TOOL now", "WORDS=$(echo of nobody) true x",
			"PATH=bin mytests x", "./run.sh all", "'./run.sh' all", "> log echo x", "./r*.sh all", "f() { true; }; f",
			"# nothing to do"}) {
			test.answers("a line of the shell: " + line, runBeside(test, home, {"--no-sandbox"}, line), 0,
				"done, and the tests pass");
		}
	}

	const testGroup GROUP("codeloop", {{"a check from elsewhere", aPathFromElsewhere},
		{"a check on a relative path", aRelativeEntryOfThePath}, {"a check out of the project", aPathOutOfTheProject},
		{"a check without its program", aLineWithoutItsProgram}, {"checks for the shell alone", linesOfAShell}});
}
