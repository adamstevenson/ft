// uninstall.sh beside another installation: what that one put into Claude Code's settings is not its own.
#include "files.h"
#include "toySources.h"

namespace {
	const std::string SETTINGS = "home/.claude/settings.json";

	std::string hookEntry(const std::string& command) {
		return R"({"hooks":{"PreToolUse":[{"hooks":[{"command":")" + command + R"("}]}]}})";
	}

	bool holdsHook(testCase& test) {
		return text::contains(test.read(SETTINGS), "ftGuard");
	}

	// One of them in the usual folder and the other in the folder two, both with the real switches.
	std::string installedElsewhere(testCase& test, const toySources& sources) {
		const std::string prefix = sources.home() + "/two";
		test.same("installed", sources.run("install.sh").exit, 0);
		test.same("installed again elsewhere", sources.run("install.sh", {"--prefix", prefix}).exit, 0);
		for(const std::string& folder : {sources.bin(), prefix + "/bin"}) sources.putRealSwitches(folder);
		return prefix;
	}

	void hooksOfTheOther(testCase& test) {
		const toySources sources(test);
		const std::string second = installedElsewhere(test, sources);
		const std::string called = sources.bin() + "/ft-hook";
		const std::string settings = hookEntry("'" + called + "' ftGuard");
		test.write(SETTINGS, settings);
		programAnswer run = sources.run("uninstall.sh", {"--prefix", second});
		test.check("the hooks of the first one stay, and it says so", run.exit == 0
			&& run.says("calls another program: '" + called) && test.read(SETTINGS) == settings, run.all());
		test.same("the programs of the second one are gone", toySources::namesIn(second + "/bin"), "");

		run = sources.run("uninstall.sh");
		test.check("the first one takes them out", run.exit == 0 && !run.says("another program") && !holdsHook(test),
			run.all());
	}

	void hooksOfBoth(testCase& test) {
		const toySources sources(test);
		const std::string second = installedElsewhere(test, sources);
		const std::string first = programAnswer::of({sources.bin() + "/ft-hook", "on", "ftGuard"}).all();
		test.check("the first one is on", holdsHook(test), first);
		const Json entries = Json::parse(test.read(SETTINGS)).value["hooks"]["PreToolUse"];
		Json both = Json::parse(hookEntry(second + "/bin/ft-hook ftGuard")).value;
		both["hooks"]["PreToolUse"].push(entries.at(0));
		test.write(SETTINGS, both.plain());
		programAnswer run = sources.run("uninstall.sh", {"--prefix", second});
		test.check("each takes its own", run.exit == 0
			&& Json::parse(test.read(SETTINGS)).value["hooks"]["PreToolUse"] == entries, run.all());

		sources.run("install.sh", {"--prefix", second});
		sources.putRealSwitches(second + "/bin");
		const std::string shared = hookEntry(sources.bin() + "/ft-hook ftGuard; " + second + "/bin/ft-hook ftGuard");
		test.write(SETTINGS, shared);
		run = sources.run("uninstall.sh", {"--prefix", second});
		test.check("one command that calls both is told, and no program goes", run.exit == 1
			&& run.complains("take it out by hand") && test.read(SETTINGS) == shared
			&& files::exists(second + "/bin/ft-hook"), run.all());

		test.makeLink(second, "link");
		test.write(SETTINGS, hookEntry("'" + second + "/bin/ft-hook' ftGuard"));
		run = sources.run("uninstall.sh", {"--prefix", test.pathOf("link")});
		test.check("a folder with two names is one", run.exit == 0 && !holdsHook(test), run.all());
	}

	void programsLinkedByHand(testCase& test) {
		const toySources sources(test);
		sources.run("install.sh");
		sources.putRealSwitches(sources.folder() + "/build");
		const std::string built = sources.folder() + "/build/ft-hook";
		files::removeFile(sources.bin() + "/ft-hook");
		test.check("linked", files::makeLink(built, sources.bin() + "/ft-hook"));
		test.write(SETTINGS, hookEntry("'" + built + "' ftGuard"));
		const programAnswer run = sources.run("uninstall.sh");
		test.check("a link to the program the settings call is no other installation", run.exit == 0
			&& !run.says("another program") && !holdsHook(test), run.all());
	}

	void linksOfTheOther(testCase& test) {
		const toySources sources(test);
		const std::string second = installedElsewhere(test, sources);
		const std::string here = sources.bin() + "/ft-hook";
		const std::string there = second + "/bin/ft-hook";
		files::removeFile(here);
		test.check("linked", files::makeLink(there, here));
		const std::string settings = hookEntry("'" + there + "' ftGuard");
		test.write(SETTINGS, settings);
		programAnswer run = sources.run("uninstall.sh", {"--parts", "hook"});
		test.check("a link to the program of another installation leaves that one its hooks", run.exit == 0
			&& run.says("another program: '" + there) && test.read(SETTINGS) == settings, run.all());

		sources.putRealSwitches(sources.folder() + "/build");
		for(const std::string& link : {here, there}) {
			files::removeFile(link);
			test.check("both linked", files::makeLink(sources.folder() + "/build/ft-hook", link));
		}
		run = sources.run("uninstall.sh", {"--parts", "hook"});
		test.check("so does one to the build that the other links to", run.exit == 0
			&& run.says("another program: '" + there) && test.read(SETTINGS) == settings, run.all());

		sources.putRealSwitches(sources.bin());
		files::removeFile(there);
		test.check("linked the other way", files::makeLink(here, there));
		run = sources.run("uninstall.sh", {"--parts", "hook"});
		test.check("a link that dies with the program here is no other installation", run.exit == 0 && !holdsHook(test),
			run.all());
	}

	void waysToCallTheOther(testCase& test) {
		const toySources sources(test);
		const std::string called = installedElsewhere(test, sources) + "/bin/ft-hook";
		for(const std::string& command : Strings{"cd /x && " + called + " ftGuard",
			"FT_CONFIG=/a/b " + called + " ftGuard", "/usr/bin/env " + called + " ftGuard",
			"$HOME/two/bin/ft-hook ftGuard", "~/two/bin/ft-hook ftGuard", R"(\"$HOME\"/two/bin/ft-hook ftGuard)",
			R"(\"${HOME}/two/bin/ft-hook\" ftGuard)",
			called + R"( \"ftGuard\")", "test -x " + called + "&&" + called + " ftGuard", called + "  ftGuard",
			called + R"(\tftGuard)", called + " 2>/dev/null ftGuard", R"(\"$HOME/two\"/bin/ft-hook ftGuard)",
			R"(~/t\\wo/bin/ft-hook ftGuard)"}) {
			const std::string settings = hookEntry(command);
			test.write(SETTINGS, settings);
			const programAnswer run = sources.run("uninstall.sh", {"--parts", "hook"});
			test.check("the program is found in: " + command, run.exit == 0 && run.says("calls another program")
				&& test.read(SETTINGS) == settings, run.all());
			sources.putRealSwitches(sources.bin());
		}
	}

	void piecesOfAnotherLeanft(testCase& test) {
		const toySources sources(test);
		const std::string second = installedElsewhere(test, sources);
		const std::string called = second + "/bin/leanft";
		for(const std::string piece : {"helper", "allow"}) {
			const programAnswer on = programAnswer::of({called, "on", piece});
			const std::string record = test.read("home/.claude/leanft.json");
			test.check(piece + " is on", on.exit == 0 && !record.empty(), on.all());
			const std::string settings = test.read(SETTINGS);
			const std::string agent = test.read("home/.claude/agents/lean-ft.md");
			programAnswer run = sources.run("uninstall.sh", {"--parts", "leanft"});
			test.check("a piece without a hook stays too, and it says so: " + piece, run.exit == 0
				&& run.says("another program did that: " + called), run.all());
			const Json files = Json::list({test.read("home/.claude/leanft.json"), test.read(SETTINGS),
				test.read("home/.claude/agents/lean-ft.md")});
			test.same("its files are as they were", files, Json::list({record, settings, agent}));
			run = sources.run("uninstall.sh", {"--parts", "leanft", "--prefix", second});
			test.check("and goes with its own program", run.exit == 0 && test.read("home/.claude/leanft.json").empty()
				&& test.read("home/.claude/agents/lean-ft.md").empty(), run.all());
			for(const std::string& folder : {sources.bin(), second + "/bin"}) sources.putRealSwitches(folder);
		}
	}

	void aRecordWithoutAProgram(testCase& test) {
		const toySources sources(test);
		const std::string second = installedElsewhere(test, sources);
		programAnswer::of({sources.bin() + "/leanft", "on"});
		Json record = Json::parse(test.read("home/.claude/leanft.json")).value;
		record.fields().erase("program");
		test.write("home/.claude/leanft.json", record.plain());
		const std::string settings = test.read(SETTINGS);
		const programAnswer run = sources.run("uninstall.sh", {"--parts", "leanft", "--prefix", second});
		test.check("what the first one added stays as its hooks do", run.exit == 0 && test.read(SETTINGS) == settings
			&& test.read("home/.claude/leanft.json") == record.plain()
			&& !test.read("home/.claude/agents/lean-ft.md").empty(), run.all());
	}

	void aColonInTheFolder(testCase& test) {
		const toySources sources(test);
		const std::string prefix = sources.home() + "/a:b";
		test.same("installed", sources.run("install.sh", {"--prefix", prefix}).exit, 0);
		sources.putRealSwitches(prefix + "/bin");
		for(const std::string program : {"ft-hook", "leanft"}) programAnswer::of({prefix + "/bin/" + program, "on"});
		test.check("on", holdsHook(test));
		const programAnswer run = sources.run("uninstall.sh", {"--prefix", prefix});
		test.check("the entries go with the programs", run.exit == 0 && !run.says("another program")
			&& Json::parse(test.read(SETTINGS)).value == Json::object() && toySources::namesIn(prefix + "/bin").empty(),
			run.all() + test.read(SETTINGS));
	}

	// The second folder never had ft-hook or leanft, and no build is there that could tell whose the entries are.
	void aFolderWithoutTheSwitches(testCase& test) {
		const toySources sources(test);
		const std::string second = sources.home() + "/two";
		sources.run("install.sh");
		sources.putRealSwitches(sources.bin());
		for(const std::string program : {"ft-hook", "leanft"}) programAnswer::of({sources.bin() + "/" + program, "on"});
		const std::string settings = test.read(SETTINGS);
		const auto withFtAlone = [&] {
			sources.run("install.sh", {"--prefix", second, "--parts", "ft"});
			for(const std::string program : {"ft-hook", "leanft"}) {
				files::removeFile(sources.folder() + "/build/" + program);
			}
		};
		withFtAlone();
		programAnswer run = sources.run("uninstall.sh", {"--prefix", second});
		test.check("entries of a program that is there stay and hold nothing up", run.exit == 0
			&& run.says("entries of ft-hook") && run.says("entries of leanft") && test.read(SETTINGS) == settings
			&& toySources::namesIn(second + "/bin").empty(), run.all());

		withFtAlone();
		Json both = Json::parse(settings).value;
		both["hooks"]["PreToolUse"].push(
			Json::parse(hookEntry("'" + second + "/bin/ft-hook' ftGuard")).value["hooks"]["PreToolUse"].at(0));
		test.write(SETTINGS, both.plain());
		run = sources.run("uninstall.sh", {"--prefix", second});
		test.check("one that names the program that is gone does", run.exit == 1 && run.complains("/bin/ft-hook is gone")
			&& files::exists(second + "/bin/ft"), run.all());
	}

	void aDryRunBesideTheOther(testCase& test) {
		const toySources sources(test);
		const std::string second = installedElsewhere(test, sources);
		programAnswer::of({sources.bin() + "/ft-hook", "on", "ftGuard"});
		programAnswer::of({second + "/bin/ft-hook", "on", "ftNudge"});
		const programAnswer run = sources.run("uninstall.sh", {"--dry-run", "--parts", "hook"});
		test.check("it tells what stays, as the real run does", run.exit == 0 && run.says("off: ftGuard")
			&& run.says("ftNudge stays, as this command calls another program") && run.says("would change: ")
			&& !run.says("would become"), run.all());
	}

	void programsOfAnOlderVersion(testCase& test) {
		const toySources sources(test);
		sources.run("install.sh");
		const std::string settings = hookEntry("'" + sources.bin() + "/ft-hook' ftGuard");
		test.write(SETTINGS, settings);
		test.write(sources.bin() + "/ft-hook", "#!/bin/sh\n"
			"echo 'ft-hook: there is no option --calling; ft-hook --help lists them' >&2\nexit 2\n", 0755);
		files::removeFile(sources.folder() + "/build/ft-hook");
		programAnswer run = sources.run("uninstall.sh", {"--parts", "hook"});
		test.check("without a build it says that the program is older, and what to run", run.exit == 1
			&& run.complains("older") && run.complains("./install.sh --parts hook")
			&& run.complains("'" + sources.bin() + "/ft-hook off'") && test.read(SETTINGS) == settings
			&& files::exists(sources.bin() + "/ft-hook"), run.all());

		sources.putRealSwitches(sources.folder() + "/build");
		run = sources.run("uninstall.sh", {"--parts", "hook"});
		test.check("the one that was built takes the entries out", run.exit == 0 && !holdsHook(test)
			&& !files::exists(sources.bin() + "/ft-hook"), run.all());
	}

	void aWrapperOfTheOwner(testCase& test) {
		const toySources sources(test);
		sources.run("install.sh");
		sources.putRealSwitches(sources.bin());
		const std::string settings = hookEntry("/my/audit.sh " + sources.bin() + "/ft-hook ftGuard");
		test.write(SETTINGS, settings);
		const programAnswer run = sources.run("uninstall.sh", {"--parts", "hook"});
		test.check("a program that is handed the hook stays, and no program goes", run.exit == 1
			&& run.complains("take it out by hand: /my/audit.sh") && test.read(SETTINGS) == settings
			&& files::exists(sources.bin() + "/ft-hook"), run.all());
	}

	void permissionsOfAPerson(testCase& test) {
		const toySources sources(test);
		sources.run("install.sh");
		test.write(SETTINGS, R"JSON({"permissions":{"allow":["Bash(ft-hook status:*)","Bash(leanft status)"]}})JSON");
		sources.run("uninstall.sh");
		files::removeFile(sources.folder() + "/build/leanft");
		files::removeFile(sources.folder() + "/build/ft-hook");
		const programAnswer run = sources.run("uninstall.sh", {"--purge"});
		test.check("a permission to call a program is no entry of that program", run.exit == 0 && run.errors.empty(),
			run.all());
	}

	void howToGetItBack(testCase& test) {
		const toySources sources(test);
		test.write(SETTINGS, hookEntry("ft-hook ftGuard"));
		programAnswer run = sources.run("uninstall.sh", {"--prefix", test.pathOf("own place")});
		test.check("the command that installs it again names the folder", run.exit == 1
			&& run.complains("./install.sh --prefix '" + test.pathOf("own place") + "' --parts hook"), run.all());
		run = sources.run("uninstall.sh");
		test.check("unless it is the usual one", run.exit == 1 && run.complains("./install.sh --parts hook"),
			run.all());
	}

	void previews(testCase& test) {
		const toySources sources(test);
		sources.run("install.sh");
		const std::string settings = test.pathOf(SETTINGS);
		test.write(sources.bin() + "/leanft", "#!/bin/sh\necho 'leanft (global), nothing written: off: agent'\n"
			"echo '--- /home/agents/lean-ft.md would be removed'\necho '--- " + settings + " would become:'\n"
			"echo '{'\necho '  \"ftGuard\": 1'\necho '}'\n", 0755);
		const programAnswer run = sources.run("uninstall.sh", {"--dry-run"});
		test.check("a dry run says what is turned off and which files change", run.exit == 0 && run.says("off: agent")
			&& run.says("lean-ft.md would be removed") && run.says("would change: " + settings + "\n"), run.all());
		test.check("but shows no settings, as each program only takes out its own", !run.says("ftGuard")
			&& !run.says("would become"), run.output);
	}

	const testGroup GROUP("install", {{"hooks of another installation", hooksOfTheOther},
		{"hooks of two installations", hooksOfBoth}, {"pieces of another leanft", piecesOfAnotherLeanft},
		{"a record without a program", aRecordWithoutAProgram}, {"a colon in the folder", aColonInTheFolder},
		{"a folder without the switches", aFolderWithoutTheSwitches},
		{"a dry run beside another installation", aDryRunBesideTheOther},
		{"programs of an older version", programsOfAnOlderVersion}, {"a wrapper of the owner", aWrapperOfTheOwner},
		{"programs linked by hand", programsLinkedByHand}, {"links of another installation", linksOfTheOther},
		{"ways to call the other program", waysToCallTheOther},
		{"permissions that name a program", permissionsOfAPerson}, {"how to get a program back", howToGetItBack},
		{"previews of a dry run", previews}});
}
