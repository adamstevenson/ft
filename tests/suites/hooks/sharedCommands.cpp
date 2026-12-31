// ft-hook on, off and status with commands that do more than run a hook, or that run the one of another installation.
#include "files.h"
#include "hookChecks.h"

namespace {
	const std::string SETTINGS = "home/.claude/settings.json";

	programAnswer switched(const Strings& arguments) {
		Strings command = arguments;
		command.insert(command.begin(), builtPrograms::path("ft-hook"));
		return programAnswer::of(command);
	}

	// Settings with these hooks before a Bash command, an entry each.
	std::string settingsWith(const Strings& commands) {
		Json entries = Json::list();
		for(const std::string& command : commands) {
			const Json hook = Json::object({{"type", "command"}, {"command", command}});
			entries.push(Json::object({{"matcher", "Bash"}, {"hooks", Json::list({hook})}}));
		}
		return Json::object({{"hooks", Json::object({{"PreToolUse", entries}})}}).plain();
	}

	Json settingsIn(testCase& test) {
		return Json::parse(test.read(SETTINGS)).value;
	}

	void workBesideAHook(testCase& test) {
		const hookChecks home(test, {});
		const Strings commands = {
			"/x/ft-hook ftGuard; v=\"${v%'\"'}\"; /my/work.sh",
			"/x/ft-hook ftGuard; x=${v//$'\\''/}; /my/work.sh",
			"/x/ft-hook ftGuard; x=$((date); ls); /my/work.sh",
			"/x/ft-hook ftGuard; x=$[1<<2]\n/my/work.sh",
			"/x/ft-hook ftGuard; echo 'never closed; /my/work.sh",
			"/x/ft-hook ftGuard; x=`echo \\`/my/work.sh\\``",
			"/x/ft-hook ftGuard; : > /my/file", "/x/ft-hook ftGuard; > /my/file",
			"/x/ft-hook ftGuard; echo x >> /my/file",
			"/x/ft-hook ftGuard | tee /my/file", "/x/ft-hook ftGuard > /my/file", "/x/ft-hook ftGuard &> /my/file",
			"bash -c '/x/ft-hook ftGuard; : > /my/file'",
		};
		for(const std::string& command : commands) {
			const std::string own = settingsWith({command});
			test.write(SETTINGS, own);
			const programAnswer off = switched({"off"});
			test.check("off leaves it, names it and fails: " + command, off.exit == 1
				&& off.says("take it out by hand: " + command) && test.read(SETTINGS) == own, off.all());
		}
	}

	void guardsRoundAHook(testCase& test) {
		const hookChecks home(test, {});
		const Strings commands = {
			"command -v ft-hook >/dev/null && ft-hook ftGuard", "type ft-hook >/dev/null 2>&1 && ft-hook ftGuard",
			"which ft-hook >/dev/null && ft-hook ftGuard", "hash ft-hook 2>/dev/null && ft-hook ftGuard",
			"cat | /x/ft-hook ftGuard", "input=$(cat); echo \"$input\" | /x/ft-hook ftGuard",
			"/x/ft-hook ftGuard || echo failed >&2", "/x/ft-hook ftGuard || printf 'failed\\n' 1>&2",
			"[[ -x /x/ft-hook ]] && /x/ft-hook ftGuard", "/x/ft-hook ftGuard 2> /dev/null | tee /dev/stderr",
		};
		for(const std::string& command : commands) {
			test.write(SETTINGS, settingsWith({command}));
			const programAnswer off = switched({"off"});
			test.check("off takes it out: " + command, off.exit == 0 && settingsIn(test) == Json::object(), off.all());
		}
		for(const std::string& command : Strings{"command -v ft-hook ftGuard", "which ft-hook ftGuard"}) {
			test.write(SETTINGS, settingsWith({command}));
			test.same("this runs none: " + command, switched({"status", "ftGuard"}).exit, 1);
		}
	}

	void programsHandedAHook(testCase& test) {
		const hookChecks home(test, {});
		const Strings wrapped = {"/my/wrapper.sh /x/ft-hook ftGuard", "python3 /my/audit.py --run /x/ft-hook ftGuard",
			"bash /my/run.sh /x/ft-hook ftGuard", "nohup /my/work.sh /x/ft-hook ftGuard", "ssh box /x/ft-hook ftGuard",
			"timeout 5 /my/wrapper.sh /x/ft-hook ftGuard", "php /my/wrapper.php /x/ft-hook ftGuard",
			"bash -c '/my/wrapper.sh /x/ft-hook ftGuard'", "find /x -name ft-hook -exec /x/ft-hook ftGuard \\;"};
		for(const std::string& command : wrapped) {
			const std::string own = settingsWith({command});
			test.write(SETTINGS, own);
			const programAnswer on = switched({"on", "ftGuard"});
			test.check("on leaves it and says so: " + command, on.exit == 0 && on.says("in a command of yours")
				&& test.read(SETTINGS) == own, on.all());
			const programAnswer off = switched({"off"});
			test.check("off leaves it, names it and fails", off.exit == 1 && off.says("take it out by hand: " + command)
				&& test.read(SETTINGS) == own, off.all());
		}
		for(const std::string& command : Strings{"env A=b /x/ft-hook ftGuard", "timeout --signal KILL 5 /x/ft-hook ftGuard",
			"nice -n 5 /x/ft-hook ftGuard", "nohup /x/ft-hook ftGuard", "time -p /x/ft-hook ftGuard",
			"exec /x/ft-hook ftGuard", "sudo -u me /x/ft-hook ftGuard", "ionice -c 3 nice /x/ft-hook ftGuard"}) {
			test.write(SETTINGS, settingsWith({command}));
			const programAnswer off = switched({"off"});
			test.check("off takes it out: " + command, off.exit == 0 && settingsIn(test) == Json::object(), off.all());
		}
	}

	// Each level doubled the time it took.
	void commandsInCommands(testCase& test) {
		const hookChecks home(test, {});
		const std::string command = text::repeat("eval $(", 18) + "/x/ft-hook ftGuard" + text::repeat(")", 18);
		const std::string own = settingsWith({command});
		test.write(SETTINGS, own);
		const programAnswer status = switched({"status", "ftGuard"});
		test.check("a hook far inside is found", status.exit == 0, status.all());
		test.inTime("at once", status, 2);
		const programAnswer off = switched({"off"});
		test.check("what is too much to read stays, and off names it", off.exit == 1
			&& off.says("take it out by hand: " + command) && test.read(SETTINGS) == own, off.all());
	}

	void aPlainEntryRenewedBesideASharedOne(testCase& test) {
		const hookChecks home(test, {});
		const std::string program = builtPrograms::path("ft-hook");
		const std::string shared = program + " ftGuard; /my/work.sh";
		test.write(SETTINGS, settingsWith({"/gone/ft-hook ftGuard", shared}));
		const programAnswer on = switched({"on", "ftGuard"});
		test.same("on renews the plain entry", settingsIn(test),
			Json::parse(settingsWith({shared, "'" + program + "' ftGuard"})).value);
		test.check("and tells of the other one", on.exit == 0 && on.says("in a command of yours") && on.says(shared), on.all());
		test.check("status has nothing more to advise", !switched({"status"}).says("is not there"));
		test.check("on again changes nothing", switched({"on", "ftGuard"}).says("which said so already"));

		test.write(SETTINGS, settingsWith({program + " ftGuard", "/gone/ft-hook ftGuard; /my/work.sh"}));
		const programAnswer status = switched({"status"});
		test.check("status looks at both", status.says("/gone/ft-hook is not there: change this command of yours"),
			status.all());
	}

	void aPlainEntryAndASharedOne(testCase& test) {
		const hookChecks home(test, {});
		const std::string shared = "/x/ft-hook ftGuard; /my/work.sh";
		test.write(SETTINGS, settingsWith({"/x/ft-hook ftGuard", shared}));
		const programAnswer off = switched({"off", "ftGuard"});
		test.same("the plain one goes", test.read(SETTINGS).empty(), false);
		test.same("and is written", settingsIn(test), Json::parse(settingsWith({shared})).value);
		test.check("off tells of both", off.exit == 1 && off.says("off: ftGuard")
			&& off.says("take it out by hand: " + shared), off.all());
	}

	void programsThatAreGone(testCase& test) {
		const hookChecks home(test, {});
		test.write(SETTINGS, settingsWith({"/gone/ft-hook ftGuard"}));
		programAnswer status = switched({"status"});
		test.check("on names this program in a plain entry",
			status.says("/gone/ft-hook is not there: ft-hook on ftGuard"), status.all());
		test.write(SETTINGS, settingsWith({"/gone/ft-hook ftGuard; /my/work.sh"}));
		status = switched({"status"});
		test.check("but not in a command of the owner's", !status.says("ft-hook on ftGuard")
			&& status.says("/gone/ft-hook is not there: change this command of yours by hand: /gone/ft-hook ftGuard; "
				"/my/work.sh"), status.all());
		test.write(SETTINGS, settingsWith({"/gone/ft-hook ftGuard", "/x/ft-hook ftGuard; /my/work.sh"}));
		status = switched({"status"});
		test.check("a plain entry beside one is still renewed by on",
			status.says("/gone/ft-hook is not there: ft-hook on ftGuard"), status.all());
		test.write(SETTINGS, settingsWith({"x=$(" + builtPrograms::path("ft-hook") + " ftGuard)"}));
		status = switched({"status"});
		test.check("one in $(...) is found", !status.says("is not there"), status.all());
	}

	void hooksOfAnotherInstallation(testCase& test) {
		const hookChecks home(test, {});
		for(const char* folder : {"one", "home/two"}) test.write(std::string(folder) + "/ft-hook", "#!/bin/sh\n", 0755);
		const std::string own = test.pathOf("one/ft-hook");
		const std::string other = test.pathOf("home/two/ft-hook");
		const Strings theirs = {other + " ftGuard", "cd /x && " + other + "   ftGuard", other + "\tftGuard",
			other + " 2>/dev/null ftGuard", "'" + other + "' \"ftGuard\"", "$HOME/two/ft-hook ftGuard",
			"~/two/ft-hook ftGuard", "\"$HOME\"/two/ft-hook ftGuard", "\"${HOME}/two/ft-hook\" ftGuard",
			"\"$HOME/two\"/ft-hook ftGuard", "FT_CONFIG=/a/b " + other + " ftGuard",
			"/usr/bin/env " + other + " ftGuard", "bash -c '" + other + " ftGuard'", "$ELSEWHERE/ft-hook ftGuard",
			test.pathOf("home") + "/t\\wo/ft-hook ftGuard"};
		for(const std::string& command : theirs) {
			test.write(SETTINGS, settingsWith({command, "'" + own + "' ftGuard"}));
			const programAnswer off = switched({"off", "--calling", own});
			test.check("it stays: " + command, off.exit == 0 && off.says("off: ftGuard")
				&& off.says("this command calls another program: " + command)
				&& settingsIn(test) == Json::parse(settingsWith({command})).value, off.all());
		}
		test.write(SETTINGS, settingsWith({theirs[0], own + " ftGuard"}));
		switched({"off"});
		test.same("off by a person takes every one", settingsIn(test), Json::object());
	}

	void hooksOfTheSameInstallation(testCase& test) {
		const hookChecks home(test, {});
		for(const char* folder : {"one", "two"}) test.write(std::string(folder) + "/ft-hook", "#!/bin/sh\n", 0755);
		test.makeLink("one", "link");
		test.makeFolder("third");
		test.makeLink("../one/ft-hook", "third/ft-hook");
		const std::string own = test.pathOf("one/ft-hook");
		for(const std::string& called : {own, test.pathOf("link/ft-hook"), test.pathOf("third/ft-hook"),
			test.pathOf("gone/ft-hook")}) {
			test.write(SETTINGS, settingsWith({called + " ftGuard"}));
			switched({"off", "--calling", own});
			test.same("it goes: " + called, settingsIn(test), Json::object());
		}
		test.write(SETTINGS, settingsWith({test.pathOf("two/ft-hook") + " ftGuard"}));
		switched({"off", "--calling", own, "--calling=" + test.pathOf("two/ft-hook")});
		test.same("it may have several paths", settingsIn(test), Json::object());
		test.write("a:b/ft-hook", "#!/bin/sh\n", 0755);
		test.write(SETTINGS, settingsWith({"'" + test.pathOf("a:b/ft-hook") + "' ftGuard"}));
		switched({"off", "--calling", test.pathOf("a:b/ft-hook")});
		test.same("and one with a colon in it", settingsIn(test), Json::object());
		test.check("on has no such option", switched({"on", "--calling", own}).complains("--calling belongs to"));
		test.check("it takes a value", switched({"off", "--calling="}).complains("--calling needs a value"));
	}

	void aDryRunOfOff(testCase& test) {
		const hookChecks home(test, {});
		const std::string shared = "/x/ft-hook ftGuard; /my/work.sh";
		test.write(SETTINGS, settingsWith({"/x/ft-hook ftGuard", shared}));
		const programAnswer dry = switched({"off", "--dry-run"});
		test.check("what stays is told before the settings are shown", dry.exit == 1
			&& dry.output.find("take it out by hand") < dry.output.find("would become:")
			&& dry.says("would become:"), dry.all());
	}

	const testGroup GROUP("hooks", {{"work beside a hook", workBesideAHook}, {"guards round a hook", guardsRoundAHook},
		{"programs handed a hook", programsHandedAHook}, {"commands in commands", commandsInCommands},
		{"a plain entry renewed beside a shared one", aPlainEntryRenewedBesideASharedOne},
		{"a dry run of off", aDryRunOfOff},
		{"a plain entry and a shared one", aPlainEntryAndASharedOne}, {"programs that are gone", programsThatAreGone},
		{"hooks of another installation", hooksOfAnotherInstallation},
		{"hooks of the same installation", hooksOfTheSameInstallation}});
}
