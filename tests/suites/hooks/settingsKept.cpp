// ft-hook on and off: what of the settings must not get lost, whoever wrote it and whatever goes wrong meanwhile.
#include "files.h"
#include "hookChecks.h"

namespace {
	const std::string SETTINGS = "home/.claude/settings.json";

	programAnswer switched(const Strings& arguments) {
		Strings command = arguments;
		command.insert(command.begin(), builtPrograms::path("ft-hook"));
		return programAnswer::of(command);
	}

	std::string modeOf(const std::string& path) {
		const auto status = files::status(path);
		if(!status) return "none";
		return text::format("%o", status->st_mode & 0777U);
	}

	// Settings with one hook before a Bash command.
	std::string settingsWith(const std::string& command) {
		const Json hook = Json::object({{"type", "command"}, {"command", command}});
		const Json entry = Json::object({{"matcher", "Bash"}, {"hooks", Json::list({hook})}});
		return Json::object({{"hooks", Json::object({{"PreToolUse", Json::list({entry})}})}}).plain();
	}

	void commandsThatOnlyMentionAHook(testCase& test) {
		const hookChecks home(test, {});
		const Strings others = {"logger 'Bash call, checked by ft-hook ftGuard'",
			"tee -a log | /x/my-ft-hook ftGuard", "ft-hook ftGuardExtra --mine", "mine.sh # not ft-hook ftGuard",
			"grep -c 'ft-hook ftGuard' /tmp/log", "wc -c '/x/ft-hook ftGuard'",
			"logger -c 'checked by ft-hook ftGuard'", "echo ft-hook ftGuard", "echo ft-hook; ftGuard"};
		for(const std::string& command : others) {
			const std::string own = settingsWith(command);
			test.write(SETTINGS, own);
			test.same("not on: " + command, switched({"status", "ftGuard"}).exit, 1);
			switched({"off"});
			test.same("off leaves it", test.read(SETTINGS), own);
			switched({"on", "ftGuard"});
			switched({"off", "ftGuard"});
			test.same("and so do on and off", Json::parse(test.read(SETTINGS)).value, Json::parse(own).value);
		}
	}

	void waysToRunAHook(testCase& test) {
		const hookChecks home(test, {});
		const Strings ways = {"ft-hook ftGuard", "'/a folder/ft-hook' ftGuard", "\"/a folder/ft-hook\" ftGuard",
			"\"$HOME\"/bin/ft-hook ftGuard", "FT_CONFIG=x timeout 5 /x/ft-hook ftGuard 2>/dev/null",
			"cd /x && ft-hook ftGuard", "/x/ft-hook ftGuard; exit 0", "(cd /x && ./ft-hook ftGuard)",
			"bash -c '/x/ft-hook ftGuard'", "sh -ec \"test -x /x/ft-hook && /x/ft-hook ftGuard\"",
			"/x/ft-hook ftGuard||true", "/x/ft-hook ftGuard;exit 0", "/x/ft-hook ftGuard&&true",
			"/x/ft-hook ftGuard|tee /dev/stderr", "/x/ft-hook ftGuard>/dev/null", "x=$(ft-hook ftGuard)",
			"`/x/ft-hook ftGuard`", "$(/x/ft-hook ftGuard)", "eval '/x/ft-hook ftGuard'",
			"bash -c -- '/x/ft-hook ftGuard'", "if test -x /x/ft-hook; then /x/ft-hook 'ftGuard'; fi",
			"{ /x/ft-hook ftGuard; }", "bash -c \"$HOME/bin/ft-hook ftGuard\""};
		for(const std::string& command : ways) {
			test.write(SETTINGS, settingsWith(command));
			test.same("on: " + command, switched({"status", "ftGuard"}).exit, 0);
			switched({"on", "ftGuard"});
			const Json settings = Json::parse(test.read(SETTINGS)).value;
			test.same("on adds no second one", settings["hooks"]["PreToolUse"].size(), 1);
			switched({"off"});
			test.same("off takes it out", Json::parse(test.read(SETTINGS)).value, Json::object());
		}
	}

	void hooksInCommandsOfTheOwner(testCase& test) {
		const hookChecks home(test, {});
		const Strings commands = {"/my/own.sh; /x/ft-hook ftGuard; /my/after.sh", "/x/ft-hook ftGuard || /my/own.sh",
			"bash -c '/my/own.sh && /x/ft-hook ftGuard'", "x=$(/x/ft-hook ftGuard); /my/own.sh \"$x\"",
			"/x/ft-hook ftGuard|tee /tmp/l"};
		for(const std::string& command : commands) {
			const std::string own = settingsWith(command);
			test.write(SETTINGS, own);
			test.same("it is on: " + command, switched({"status", "ftGuard"}).exit, 0);
			const programAnswer on = switched({"on", "ftGuard"});
			test.check("on leaves it and says so", on.exit == 0 && on.says("in a command of yours") && on.says(command)
				&& test.read(SETTINGS) == own, on.all());
			const programAnswer off = switched({"off"});
			test.check("off leaves it, names it and fails", off.exit == 1 && off.says("take it out by hand: " + command)
				&& test.read(SETTINGS) == own, off.all());
		}
		switched({"on", "searchGuard"});
		const programAnswer off = switched({"off"});
		test.check("the others go", off.exit == 1 && off.says("off: searchGuard")
			&& !text::contains(test.read(SETTINGS), "searchGuard"), off.all());
	}

	void settingsRefused(testCase& test) {
		const hookChecks home(test, {});
		const std::vector<std::pair<std::string, std::string>> refused = {
			{R"({"permissions":{"deny":["Edit"]},"permissions":{"allow":["WebFetch"]}})", "gives a key twice"},
			{R"({"hooks":{},"x":"\ud800"})", "first half of a character"}, {"[]", "it has to be one object, {...}"}};
		for(const auto& [settings, words] : refused) {
			test.write(SETTINGS, settings);
			const programAnswer on = switched({"on"});
			test.check("refused for its own reason: " + settings, on.exit == 1 && on.complains(words), on.all());
			test.same("and left alone", test.read(SETTINGS), settings);
		}
	}

	// Either call may be told to run again, but none may say that it is on when it is not.
	void twoCallsAtOnce(testCase& test) {
		const hookChecks home(test, {});
		const std::string both = "for name in ftGuard searchGuard; do "
			"{ \"$0\" on $name >/dev/null 2>&1 && echo $name; } & done; wait";
		for(const std::string before : {"", "{\"model\": \"opus\"}"}) {
			for(int round = 0; round < 15; round++) {
				files::removeFile(test.pathOf(SETTINGS));
				if(!before.empty()) test.write(SETTINGS, before);
				const programAnswer done =
					programAnswer::of({"/bin/sh", "-c", both, builtPrograms::path("ft-hook")});
				test.check("one of the calls succeeds", !done.output.empty());
				const std::string settings = test.read(SETTINGS);
				for(const std::string& name : text::split("\n", text::trim(done.output))) {
					test.check("a call that says so did turn " + name + " on", text::contains(settings, name), settings);
				}
			}
		}
		test.same("no temporary file is left", files::matching(test.pathOf("home/.claude/.settings*")).size(), 0);
	}

	void aLockThatIsKept(testCase& test) {
		const hookChecks home(test, {});
		test.makeFolder("home/.claude");
		const programAnswer on = programAnswer::of({"/bin/sh", "-c",
			"flock \"$1\" sleep 6 & sleep 0.3; \"$0\" on ftGuard; code=$?; kill $!; exit $code",
			builtPrograms::path("ft-hook"), test.pathOf("home/.claude")});
		test.check("a lock another program keeps does not hold it up for long",
			on.exit == 0 && text::contains(test.read(SETTINGS), "ftGuard"), on.all());
		test.inTime("and it goes on", on, 5);
	}

	void aDiskThatIsFull(testCase& test) {
		const hookChecks home(test, {});
		const std::string limited = "trap '' XFSZ; ulimit -f 1; exec \"$0\" on ftGuard searchGuard ftNudge "
			"cleanCodeLint cleanCodeNudge cleanCodeGate reviewGate";
		const programAnswer on = programAnswer::of({"/bin/sh", "-c", limited, builtPrograms::path("ft-hook")});
		test.check("settings that cannot be written whole are told, and nothing is said to be on", on.exit == 1
			&& on.complains("cannot write") && !on.says("on: "), on.all());
		test.same("and nothing of them is left",
			files::names(test.pathOf("home/.claude")).value_or(Strings{"no folder"}), Json::list());
	}

	void theFirstSettings(testCase& test) {
		const hookChecks home(test, {});
		const programAnswer on = programAnswer::of({"/bin/sh", "-c", "umask 027; exec \"$0\" on",
			builtPrograms::path("ft-hook")});
		test.same("new settings have the mode of any new file", Json::list({on.exit, modeOf(test.pathOf(SETTINGS))}),
			Json::list({0, "640"}));
	}

	void aLinkToNoFileYet(testCase& test) {
		const hookChecks home(test, {});
		test.makeFolder("home/dotfiles");
		test.makeLink("../dotfiles/claude.json", SETTINGS);
		test.makeLink("second.json", "home/dotfiles/claude.json");
		const programAnswer on = switched({"on"});
		test.check("the file a link leads to is made, and the link stays", on.exit == 0
			&& files::isLink(test.pathOf(SETTINGS)) && files::isLink(test.pathOf("home/dotfiles/claude.json"))
			&& text::contains(test.read("home/dotfiles/second.json"), "ftGuard"), on.all());
		files::removeFile(test.pathOf(SETTINGS));
		test.makeLink("settings.json", SETTINGS);
		const programAnswer loop = switched({"on"});
		test.check("a link to itself is told", loop.exit == 1 && loop.complains("cannot write"), loop.all());
	}

	const testGroup GROUP("hooks", {{"commands that only mention a hook", commandsThatOnlyMentionAHook},
		{"ways to run a hook", waysToRunAHook},
		{"hooks in commands of the owner", hooksInCommandsOfTheOwner}, {"settings refused", settingsRefused},
		{"two calls at once", twoCallsAtOnce}, {"a lock that is kept", aLockThatIsKept},
		{"a disk that is full", aDiskThatIsFull},
		{"the first settings", theFirstSettings}, {"a link to no file yet", aLinkToNoFileYet}});
}
