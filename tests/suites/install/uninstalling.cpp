// uninstall.sh: the switches, the registration and the programs, and what stays.
#include "files.h"
#include "toySources.h"

namespace {
	// Everything installed and registered, and what the programs leave as they run.
	void installAll(testCase& test, const toySources& sources) {
		test.same("installed", sources.run("install.sh", {"--register"}).exit, 0);
		test.write(sources.home() + "/.config/ft/config.json", "{}\n");
		test.write(sources.home() + "/.local/state/ft/tail/x", "1\n");
		test.write(sources.home() + "/.claude/review-gate-skips.log", "skipped\n");
		test.write(sources.home() + "/.claude/settings.json", "{}\n");
		test.write(sources.bin() + "/other", "");
		sources.calls();
	}

	// How uninstall.sh calls a switch of the programs in the usual folder.
	std::string switchedOff(const toySources& sources, const std::string& call) {
		const std::string program = call.substr(0, call.find(' '));
		return call + " --calling " + sources.bin() + "/" + program;
	}

	void everything(testCase& test) {
		const toySources sources(test);
		installAll(test, sources);
		programAnswer run = sources.run("uninstall.sh");
		test.check("it ends well", run.exit == 0 && run.errors.empty(), run.all());
		test.same("the switches come first, then the registration", sources.calls(),
			switchedOff(sources, "leanft uninstall") + "\n" + switchedOff(sources, "ft-hook off")
				+ "\nclaude mcp get ftmcp\nclaude mcp remove --scope user ftmcp\n");
		test.same("the programs are gone, and no other", toySources::namesIn(sources.bin()), "other");
		test.same("the server is not registered", sources.registered(), "");
		test.check("the settings and the state stay, and it says so",
			files::exists(sources.home() + "/.config/ft/config.json") && files::exists(sources.home() + "/.local/state/ft")
				&& run.says("kept: " + sources.home() + "/.config/ft (--purge")
				&& run.says("kept: " + sources.home() + "/.local/state/ft (--purge"), run.output);

		run = sources.run("uninstall.sh");
		test.check("a second time there is nothing to do",
			run.exit == 0 && run.errors.empty() && !run.says("removed"), run.all());

		run = sources.run("uninstall.sh", {"--purge"});
		test.check("--purge takes them out too", run.exit == 0 && !files::exists(sources.home() + "/.config/ft")
			&& !files::exists(sources.home() + "/.local/state/ft")
			&& !files::exists(sources.home() + "/.claude/review-gate-skips.log"), run.all());
		test.check("but not Claude Code's own settings", files::exists(sources.home() + "/.claude/settings.json"));
	}

	void dryRun(testCase& test) {
		const toySources sources(test);
		installAll(test, sources);
		const programAnswer run = sources.run("uninstall.sh", {"--dry-run", "--purge"});
		test.check("it says what it would do", run.exit == 0 && run.says("would remove: " + sources.bin() + "/ft-full")
			&& run.says("would run: claude mcp remove --scope user ftmcp")
			&& run.says("would remove: " + sources.home() + "/.config/ft"), run.all());
		test.same("the switches are asked to do the same", sources.calls(),
			switchedOff(sources, "leanft uninstall") + " --dry-run\n" + switchedOff(sources, "ft-hook off")
				+ " --dry-run\nclaude mcp get ftmcp\n");
		test.same("nothing is gone", toySources::namesIn(sources.bin()),
			"codeloop ft ft-full ft-hook ft-mcp leanft other");
		test.check("the settings are there", files::exists(sources.home() + "/.config/ft/config.json"));
	}

	void someParts(testCase& test) {
		const toySources sources(test);
		installAll(test, sources);
		sources.run("uninstall.sh", {"--parts", "ft,hook"});
		test.same("ft-full stays for the server", toySources::namesIn(sources.bin()),
			"codeloop ft-full ft-mcp leanft other");
		test.same("no other part is touched", sources.calls(), switchedOff(sources, "ft-hook off") + "\n");
		test.answers("--purge is for all of them", sources.run("uninstall.sh", {"--parts=mcp", "--purge"}), 1,
			"--purge goes with all parts");
		sources.run("uninstall.sh", {"--parts", "mcp"});
		test.same("and goes with it", toySources::namesIn(sources.bin()), "codeloop leanft other");
	}

	void neverInstalled(testCase& test) {
		const toySources sources(test);
		programAnswer run = sources.run("uninstall.sh", {"--purge"});
		test.check("with nothing there it says so, as the folder may be the wrong one", run.exit == 0
			&& run.lines().size() == 1 && run.says("No program of ft is in " + sources.bin()) && run.says("--prefix"),
			run.all());

		sources.run("install.sh", {"--parts=ft"});
		run = sources.run("uninstall.sh");
		test.check("with one part there it removes that one",
			run.exit == 0 && toySources::namesIn(sources.bin()).empty(), run.all());
		test.answers("an option there is none of", sources.run("uninstall.sh", {"--all"}), 1, "no option '--all'");

		sources.run("install.sh", {"--parts=codeloop"});
		run = sources.run("uninstall.sh");
		test.check("codeloop alone counts as a program that is there", run.exit == 0 && !run.says("No program of ft")
			&& toySources::namesIn(sources.bin()).empty(), run.all());
	}

	void switchThatFails(testCase& test) {
		const toySources sources(test);
		installAll(test, sources);
		toySources::breakProgram("ft-hook");
		const std::string settings = sources.home() + "/.claude/settings.json";
		test.write(settings, R"({"hooks":{"Stop":[{"hooks":[{"command":"ft-hook cleanCodeGate"}]}]}})");
		programAnswer run = sources.run("uninstall.sh");
		test.check("the settings still call it, so it stays", run.exit == 1 && run.complains("ft-hook is broken")
			&& run.complains(settings + " names ft-hook") && files::exists(sources.bin() + "/ft-hook"), run.all());

		test.write(settings, "{}\n");
		run = sources.run("uninstall.sh");
		test.check("a program from before the switch goes when no setting names it",
			run.exit == 0 && toySources::namesIn(sources.bin()) == "other", run.all());
	}

	// A program was deleted by hand, or by make uninstall, and Claude Code's settings still hold what it put there.
	void programThatIsGone(testCase& test) {
		const toySources sources(test);
		installAll(test, sources);
		const std::string settings = sources.home() + "/.claude/settings.json";
		const std::string record = sources.home() + "/.claude/leanft.json";
		test.write(settings, R"({"hooks":{"PreToolUse":[{"hooks":[{"command":"')" + sources.bin()
			+ R"(/ft-hook' ftGuard"}]}]}})");
		test.write(record, "{}");
		const programAnswer made = sources.make({"uninstall", "PARTS=hook leanft"});
		test.check("make uninstall says that the entries are still there", made.exit == 0
			&& made.says("still have entries of ft-hook") && made.says("still have entries of leanft"), made.all());
		programAnswer run = sources.run("uninstall.sh", {"--dry-run"});
		test.check("the programs of the build take them out", run.exit == 0
			&& text::contains(sources.calls(), switchedOff(sources, "leanft uninstall") + " --dry-run\n"
				+ switchedOff(sources, "ft-hook off") + " --dry-run\n"), run.all());

		files::removeFile(sources.folder() + "/build/ft-hook");
		run = sources.run("uninstall.sh");
		test.check("without a build it stops and says how to go on", run.exit == 1
			&& run.complains(settings + " has its entries") && run.complains("./install.sh --parts hook")
			&& files::exists(sources.bin() + "/ft"), run.all());

		test.write(settings, "{}");
		files::removeFile(sources.folder() + "/build/leanft");
		test.answers("so it does for leanft, by its record", sources.run("uninstall.sh"), 1, "./install.sh --parts leanft");
		files::removeFile(record);
		test.same("with no entries left it removes the rest", sources.run("uninstall.sh").exit, 0);
		test.same("all of it", toySources::namesIn(sources.bin()), "other");
	}

	void anotherFolder(testCase& test) {
		const toySources sources(test);
		installAll(test, sources);
		sources.putRealSwitches(sources.folder() + "/build");
		const std::string called = sources.bin() + "/ft-hook";
		const std::string settings = R"({"hooks":{"PreToolUse":[{"hooks":[{"command":"')" + called
			+ R"(' ftGuard"}]}]}})";
		test.write(sources.home() + "/.claude/settings.json", settings);
		const programAnswer run = sources.run("uninstall.sh", {"--prefix", test.pathOf("elsewhere")});
		test.check("the entries of the programs in another folder stay, and it names them", run.exit == 0
			&& run.says("No program of ft is in " + test.pathOf("elsewhere/bin")) && run.says("calls another program: '" + called)
			&& test.read("home/.claude/settings.json") == settings, run.all());
	}

	void copiesOfSettings(testCase& test) {
		const toySources sources(test);
		installAll(test, sources);
		const std::string copy = sources.home() + "/.claude/settings.json.bak-";
		test.write(copy + "leanft-20260101-120000", "{}");
		test.write(copy + "ft-hook-20260101-120000", "{}");
		const programAnswer run = sources.run("uninstall.sh", {"--purge"});
		test.check("--purge leaves the copies of the settings and names them",
			run.says("copies of your settings from before a change (2), ") && run.says(copy + "*")
				&& files::exists(copy + "leanft-20260101-120000"), run.all());
	}

	void registrationsLeftAlone(testCase& test) {
		const toySources sources(test);
		installAll(test, sources);
		sources.registerServer("/opt/other/ft-mcp");
		programAnswer run = sources.run("uninstall.sh", {"--parts=mcp"});
		test.answers("one that starts another program is kept", run, 0, "which starts another program");
		test.same("as it was", sources.registered(), "/opt/other/ft-mcp");

		sources.run("install.sh", {"--parts=mcp"});
		test.write(sources.home() + "/.claude.json", R"({"projects":{"/work/shop":{"mcpServers":{"ftmcp":{"command":")"
			+ sources.bin() + R"(/ft-mcp"}}}}})");
		test.answers("one of a single project stays, and it says how to take it out",
			sources.run("uninstall.sh", {"--parts=mcp"}), 0, "'claude mcp remove ftmcp' takes it out in that project's folder");

		sources.run("install.sh", {"--parts=mcp"});
		test.write(sources.home() + "/.claude.json",
			R"({"mcpServers":{"ftmcp":{"command":")" + sources.bin() + R"(/ft-mcp"}}})");
		run = programAnswer::ofShell("PATH=/usr/bin:/bin; command -v claude && exit 9; sources/uninstall.sh --parts=mcp");
		if(run.exit == 9) return;
		test.answers("without the program claude it names the file", run, 0,
			"kept: the registration of ftmcp in " + sources.home() + "/.claude.json");
	}

	const testGroup GROUP("install", {{"uninstalling everything", everything}, {"a dry run", dryRun},
		{"uninstalling some parts", someParts}, {"uninstalling what never was", neverInstalled},
		{"a switch that fails", switchThatFails}, {"a program that is gone", programThatIsGone},
		{"programs in another folder", anotherFolder}, {"copies of the settings", copiesOfSettings},
		{"registrations left alone", registrationsLeftAlone}});
}
