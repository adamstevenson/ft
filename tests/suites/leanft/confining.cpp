// leanft on --sandbox: what it writes, and what a check may do then. Where the kernel has no sandbox it is refused, and
// the rest is left out.
#include "leanftHome.h"
#include "sandbox.h"
#include "wallClock.h"

#include <csignal>
#include <thread>

namespace {
	bool canConfine() {
		return sandbox::missing().empty();
	}

	// What the hook says of an edit in the project.
	std::string saidOf(const hookChecks& checks, const Strings& hook) {
		const std::string path = checks.projectFolder() + "/a.txt";
		const Json edits = Json::object({{path, hookChecks::replacing("a", "b")}});
		const Json answer = checks.answerTo(hook, checks.projectEdit(edits, "confined", hookChecks::wrote(path)));
		return answer["hookSpecificOutput"]["additionalContext"].text();
	}

	Strings confined(const std::string& check) {
		return {"autoCheck", "--sandbox", check};
	}

	// Of the test's temporary folder, those a sandbox has made.
	Strings foldersLeft(testCase& test) {
		return files::matching(test.pathOf("temporary") + "/ft-sandbox-*");
	}

	void whatIsWritten(testCase& test) {
		const leanftHome leanft(test);
		leanft.registerServer();
		const auto on = leanft.run({"on", "check", "gate", "helper", "allow", "--check", "npm test", "--sandbox"});
		if(!canConfine()) {
			test.check("a kernel without it is told of", on.exit == 1 && on.hasAll({"leanft: --sandbox: "}), on.said);
			test.same("and nothing is written", leanft.settingsText(), "");
			return;
		}
		test.check("on says where the check runs", on.exit == 0
			&& on.hasAll({"npm test, in a sandbox, 120 seconds at most"}) && !on.hasAll({"with your rights"}), on.said);
		test.check("it stands in the command of each hook",
			text::endsWith(leanft.commandAt("PostToolUse"), "autoCheck --sandbox 'npm test'")
				&& text::endsWith(leanft.commandAt("Stop"), "doneGate --sandbox 'npm test'"), leanft.settingsText());
		test.check("and in the helper's",
			text::contains(leanft.agent(), "autoCheck --sandbox 'npm test'"), leanft.agent());
		files::removeFile(leanft.folder() + "/.claude/leanft.json");
		leanft.run({"on", "gate", "--check", "make check"});
		test.check("a later call keeps it, even without leanft's record",
			text::endsWith(leanft.commandAt("Stop"), "doneGate --sandbox 'make check'"), leanft.commandAt("Stop"));
		leanft.run({"on", "gate", "--no-sandbox"});
		test.check("until it is taken back", text::endsWith(leanft.commandAt("Stop"), "doneGate 'make check'")
			&& text::endsWith(leanft.commandAt("PostToolUse"), "autoCheck 'make check'")
			&& !text::contains(leanft.agent(), "--sandbox"), leanft.settingsText() + leanft.agent());
	}

	void whatACheckMayDo(testCase& test) {
		if(!canConfine()) return;
		const hookChecks checks(test, {builtPrograms::path("leanft"), "hook"});
		test.write("secret.txt", "of the user\n");
		test.check("without it a check reads what the user can",
			text::contains(saidOf(checks, {"autoCheck", "cat ../secret.txt"}), "of the user"));
		const std::string said = saidOf(checks,
			confined("cat ../secret.txt; echo x > ../out.txt; echo in > in.txt; exit 1"));
		test.check("with it a check fails as it would without", text::contains(said, ": exit 1 ("), said);
		test.check("it cannot read beside the project", !text::contains(said, "of the user"), said);
		test.check("nor write there", !files::exists(test.pathOf("out.txt")), said);
		test.same("but in the project it can", test.read("project/in.txt"), "in\n");
		const std::string own = saidOf(checks, confined("echo kept > \"$TMPDIR/a\" && cat \"$TMPDIR/a\""));
		test.check("and in a temporary folder of its own",
			text::contains(own, "exit 0") && text::endsWith(own, "\nkept"), own);
		test.same("which goes with it", foldersLeft(test).size(), 0);
		checks.holds("the gate runs it so too", {"doneGate", "--sandbox", "cat ../secret.txt"},
			checks.turnEnd("confined"), "ermission denied");

		testEnvironment::set("HOME", checks.projectFolder());
		const std::string home = saidOf(checks, confined("echo in the home"));
		test.check("a session in the home folder is told why its check does not run",
			text::contains(home, "was not run: ") && text::contains(home, "holds your home folder"), home);
	}

	void aPhpFile(testCase& test) {
		if(!canConfine() || process::find("php").empty()) return;
		const hookChecks checks(test, {builtPrograms::path("leanft"), "hook"});
		test.write("project/tests.php", "<?php\necho sys_get_temp_dir(), \"\\n\";\n");
		const std::string said = saidOf(checks, confined("tests.php"));
		test.check("a PHP file runs in it as well",
			text::contains(said, "exit 0") && text::contains(said, "/ft-sandbox-"), said);
		test.write("project/tests.php", "<?php\nsleep(30);\n");
		const std::string late = saidOf(checks, confined("tests.php"));
		test.check("one that takes too long is ended", text::contains(late, "KILLED after 12 seconds"), late);
		test.check("and its temporary folder goes all the same", foldersLeft(test).empty(), late);
	}

	// The process that holds the sandbox for a check in the folder, 0 for none.
	pid_t supervisorIn(const std::string& folder) {
		const std::string words = std::string("confined") + '\0' + folder + '\0';
		for(const std::string& name : files::names("/proc").value_or(Strings{})) {
			if(text::toInteger(name) <= 0) continue;
			const std::string command = files::read("/proc/" + name + "/cmdline").value_or("");
			if(text::contains(command, words)) return static_cast<pid_t>(text::toInteger(name));
		}
		return 0;
	}

	// One that cannot heed the request to end is killed, and so cannot remove its folder.
	void supervisorThatHangs(testCase& test) {
		if(!canConfine() || process::find("php").empty()) return;
		const hookChecks checks(test, {builtPrograms::path("leanft"), "hook"});
		test.write("project/tests.php", "<?php\nfile_put_contents('started', '1');\nsleep(60);\n");
		pid_t stopped = 0;
		std::thread stopping([&]() {
			const double latest = wallClock::preciseNow() + 10;
			while(!files::exists(checks.projectFolder() + "/started") && wallClock::preciseNow() < latest) {
				wallClock::sleep(0.02);
			}
			stopped = supervisorIn(checks.projectFolder());
			if(stopped > 0) ::kill(stopped, SIGSTOP);
		});
		const std::string late = saidOf(checks, confined("tests.php"));
		stopping.join();
		test.check("a check whose sandbox hangs is ended",
			stopped > 0 && text::contains(late, "KILLED after 12 seconds"), late);
		test.check("and leaves no temporary folder", foldersLeft(test).empty(), late);
	}

	const testGroup GROUP("leanft", {{"what --sandbox writes", whatIsWritten},
		{"what a confined check may do", whatACheckMayDo}, {"a confined PHP file", aPhpFile},
		{"a sandbox that hangs", supervisorThatHangs}});
}
