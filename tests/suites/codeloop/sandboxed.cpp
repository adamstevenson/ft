// The sandbox of codeloop, which holds the tools, the tests after an edit and the tests at the end of a turn alike.
// Where the kernel has no such sandbox these tests are left out, and codeloop does not start without --no-sandbox.
#include "loopHome.h"
#include "sandbox.h"

namespace {
	// Fails unless it is held to the project as the options of the run say.
	const std::string PROBE = R"SH(#!/bin/sh
refused() {
	if (eval "$1") 2>/dev/null; then echo "FAILED: could $1"; failed=1; fi
}
refused 'echo x > ../outside'
refused 'cat ../home/secret'
refused 'python3 -c "import socket; socket.socket(socket.AF_INET)"'
echo x > inside || failed=1
echo x > "$TMPDIR/scratch" || failed=1
if [ -n "$ANTHROPIC_API_KEY" ]; then echo "FAILED: has the key"; failed=1; fi
exit ${failed:-0}
)SH";

	Json calling(const Strings& program) {
		const Json arguments = Json::object({{"command", program[0]},
			{"args", Strings(program.begin() + 1, program.end())}});
		return Json::list({"ft_exec", arguments});
	}

	Json writing(const std::string& file) {
		return Json::list({"ft_write", Json::object({{"file", file}, {"content", "x\n"}})});
	}

	void testsAndTools(testCase& test) {
		if(!sandbox::missing().empty()) return;
		const loopHome home(test);
		test.write("project/check.sh", PROBE, 0755);
		test.write("home/secret", "s3cret\n");
		testEnvironment::set("ANTHROPIC_API_KEY", "key");
		const std::string outside = test.pathOf("outside");
		const Json reading = calling({"python3", "-c", "print(open('" + test.pathOf("home/secret") + "').read())"});
		const Json calls = Json::list({writing(test.pathOf("project/new")), writing(outside), reading});
		home.plays({Json::object({{"calls", calls}})});
		const programAnswer run = home.run({"--check", "check.sh"});
		test.answers("the tests at the end of the turn are held", run, 0, "done, and the tests pass");
		const std::string hookWords = text::join("\n", home.hookWords());
		test.check("and so are those after an edit", text::contains(hookWords, "check.sh: exit 0"), hookWords);
		test.check("the tools write in the project", files::exists(test.pathOf("project/new")), run.all());
		test.check("and not beside it", !files::exists(outside));
		const std::string answers = text::join("\n", home.toolAnswers());
		test.check("nor do they read the home folder",
			!text::contains(answers, "s3cret") && text::contains(answers, "Permission denied"), answers);
		test.check("the model is told what it can use", text::contains(home.optionGiven("--system-prompt"),
			"can write only in this folder and in the temporary folder that TMPDIR names, and have no network"));
		home.leavesNoFile("no temporary file is left");
	}

	void openings(testCase& test) {
		if(!sandbox::missing().empty()) return;
		const loopHome home(test);
		test.write("home/secret", "s3cret\n");
		test.makeFolder("beside");
		const std::string check = "cat ../home/secret && echo x > ../beside/file && "
			"python3 -c 'import socket; socket.socket(socket.AF_INET)'";
		home.plays({Json::object({{"calls", Json::list({writing(test.pathOf("beside/other"))})}})});
		const programAnswer run = home.run({"--read", "../home", "--write", "../beside", "--network",
			"--check", check});
		test.answers("--read, --write and --network let the tests out", run, 0, "done, and the tests pass");
		test.check("and the tools", files::exists(test.pathOf("beside/other")), text::join("\n", home.toolAnswers()));
	}

	// A tests.php has a sandbox of its own, which has to work inside this one.
	void testsInPhp(testCase& test) {
		if(!sandbox::missing().empty() || process::find("php").empty()) return;
		const loopHome home(test);
		test.write("project/tests.php", "<?php\nrequire 'sum.php';\nif(sum(1, 2) !== 3){\n\techo \"FAILED: sum\\n\";\n"
			"\texit(1);\n}\necho \"passed\\n\";\n");
		const auto sumWith = [](const std::string& sign) {
			const std::string content = "<?php\nfunction sum($a, $b){\n\treturn $a " + sign + " $b;\n}\n";
			return Json::object({{"writes", Json::object({{"sum.php", content}})}});
		};
		home.plays({sumWith("-"), sumWith("+")});
		const programAnswer run = home.run({});
		test.answers("tests.php runs without being named", run, 0, "done, and the tests pass; 2 turns");
		const Strings hookWords = home.hookWords();
		test.check("after each edit too", hookWords.size() == 2 && text::contains(hookWords[0], "FAILED: sum")
			&& text::contains(hookWords[1], "tests.php: exit 0"), text::join("\n", hookWords));
	}

	void withoutSandbox(testCase& test) {
		const loopHome home(test);
		test.write("project/check.sh", PROBE, 0755);
		test.write("home/secret", "s3cret\n");
		home.plays({Json::object()});
		test.answers("--no-sandbox holds nothing", home.run({"--no-sandbox", "--check", "check.sh", "--turns", "1"}), 1,
			"could echo x > ../outside");
	}

	void noSandboxToBeHad(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object()});
		const programAnswer run = home.run({"--folder", test.pathOf("home")});
		test.check("a run that cannot have its sandbox does not start, and says why",
			run.exit == 1 && run.complains("codeloop: ft-mcp does not start: "), run.all());
		test.same("claude was not started", test.read("log/arguments"), "");
		test.check("and there is no transcript", !files::exists(test.pathOf("home/.local")));
	}

	const testGroup GROUP("codeloop", {{"tests and tools in the sandbox", testsAndTools}, {"openings", openings},
		{"tests in php", testsInPhp},
		{"without a sandbox", withoutSandbox}, {"no sandbox to be had", noSandboxToBeHad}});
}
