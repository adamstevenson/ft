// ft-hook on, off and status: what it writes into Claude Code's settings, and what it leaves alone.
#include "files.h"
#include "hookChecks.h"
#include "programVersion.h"

namespace {
	const Strings FOR_EVERYBODY = {"ftGuard", "searchGuard", "ftNudge"};
	const Strings ALL = {"ftGuard", "searchGuard", "reviewGate", "ftNudge", "cleanCodeLint", "cleanCodeNudge",
		"cleanCodeGate"};

	// The settings of a home, and ft-hook called for them.
	class hookSwitches {
	public:
		explicit hookSwitches(testCase& test) : checks(test, {builtPrograms::path("ft-hook")}), test(test) {}

		programAnswer run(const Strings& arguments) const {
			Strings command = arguments;
			command.insert(command.begin(), builtPrograms::path("ft-hook"));
			return programAnswer::of(command);
		}

		void write(const std::string& settings) const { test.write("home/.claude/settings.json", settings); }
		std::string text() const { return test.read("home/.claude/settings.json"); }
		Json settings() const { return Json::parse(text()).value; }

		// The names of the hooks at an event, in the order of the entries.
		Strings hooksAt(const std::string& event) const {
			Strings names;
			const Json held = settings();
			for(const Json& entry : held["hooks"][event].items()) {
				for(const Json& hook : entry["hooks"].items()) names.push_back(text::split(" ", hook["command"].text()).back());
			}
			return names;
		}

		Strings on() const {
			Strings names;
			for(const char* event : {"PreToolUse", "PostToolUse", "Stop"}) {
				const Strings here = hooksAt(event);
				names.insert(names.end(), here.begin(), here.end());
			}
			std::sort(names.begin(), names.end());
			return names;
		}

		const hookChecks checks;

	private:
		testCase& test;
	};

	Json sorted(Strings names) {
		std::sort(names.begin(), names.end());
		return names;
	}

	void withoutAName(testCase& test) {
		const hookSwitches hooks(test);
		const programAnswer on = hooks.run({"on"});
		test.same("on alone turns on what suits everybody", hooks.on(), sorted(FOR_EVERYBODY));
		for(const std::string name : {"reviewGate", "cleanCodeLint", "cleanCodeNudge", "cleanCodeGate"}) {
			test.check("and names " + name, on.exit == 0 && on.says("[ ] " + name), on.all());
		}
		test.check("with what the gates cost", on.says("\"claude -p\", which costs money or quota"), on.all());
		const std::string before = hooks.text();
		test.check("on again says that it was so", hooks.run({"on"}).says("which said so already") && hooks.text() == before);
		const programAnswer off = hooks.run({"off"});
		test.check("off alone takes out every one", off.says("off: ftGuard, searchGuard, ftNudge")
			&& hooks.settings() == Json::object(), off.all() + hooks.text());
		test.check("off again has nothing to do", hooks.run({"off"}).says("nothing to take out"));
	}

	void byName(testCase& test) {
		const hookSwitches hooks(test);
		Strings all = ALL;
		all.insert(all.begin(), "on");
		hooks.run(all);
		test.same("each can be named", hooks.on(), sorted(ALL));
		test.same("status of all of them", hooks.run({"status"}).exit, 0);
		for(const std::string& name : ALL) {
			hooks.run({"off", name});
			test.check(name + " alone goes", !text::isOneOf(name, hooks.on()) && hooks.on().size() + 1 == ALL.size(),
				hooks.text());
			test.check("status " + name + " exits 1 then", hooks.run({"status", name}).exit == 1);
			hooks.run({"on", name});
			test.check("and comes back, with status 0", hooks.run({"status", name}).exit == 0, hooks.text());
		}
		hooks.run({"off"});
		test.same("status of none exits 1", hooks.run({"status"}).exit, 1);
	}

	// The event, the tools and the time each hook has in the settings.
	void whereEachHookIs(testCase& test) {
		const hookSwitches hooks(test);
		const std::string edits = "mcp__ftmcp__ft_batch|mcp__ftmcp__ft_write";
		struct place {
			std::string name;
			std::string event;
			Json matcher;
			Json timeout;
		};
		const std::vector<place> places = {{"ftGuard", "PreToolUse", "Bash", nullptr},
			{"searchGuard", "PreToolUse", "Bash", nullptr}, {"reviewGate", "PreToolUse", "mcp__ftmcp__ft_git", 240},
			{"ftNudge", "PostToolUse", "mcp__ftmcp__ft_show|mcp__ftmcp__ft_grep|" + edits, nullptr},
			{"cleanCodeLint", "PostToolUse", edits, nullptr}, {"cleanCodeNudge", "PostToolUse", edits, nullptr},
			{"cleanCodeGate", "Stop", nullptr, 240}};
		for(const place& each : places) {
			hooks.run({"on", each.name});
			const Json settings = hooks.settings();
			const Json entry = settings["hooks"][each.event].at(0);
			const Json hook = entry["hooks"].at(0);
			test.same(each.name + " is where it belongs", Json::list({entry["matcher"], hook["type"], hook["timeout"]}),
				Json::list({each.matcher, "command", each.timeout}));
			test.same("and names this program", hook["command"], "'" + builtPrograms::path("ft-hook") + "' " + each.name);
			hooks.run({"off"});
		}
	}

	void theCommandWritten(testCase& test) {
		const hookSwitches hooks(test);
		hooks.run({"on", "ftGuard"});
		const Json settings = hooks.settings();
		const std::string command = settings["hooks"]["PreToolUse"].at(0)["hooks"].at(0)["command"].text();
		const programAnswer ran = programAnswer::ofShell(command, {.input = hookChecks::bash("sed -i 's/a/b/' f").plain()});
		test.check("a shell can run it, as Claude Code does", ran.exit == 0 && ran.says("ft-guard"), ran.all());
	}

	void entriesOfOthers(testCase& test) {
		const hookSwitches hooks(test);
		const std::string own = R"({"model":"x","hooks":{"PreToolUse":[{"matcher":"Bash","hooks":[)"
			R"({"type":"command","command":"ft-hook ftGuard"},{"type":"command","command":"mine.sh"}]}],)"
			R"("Stop":[{"hooks":[{"type":"command","command":"/x/leanft hook doneGate tests.php"}]}]}})";
		hooks.write(own);
		test.check("a hook named by hand is known", hooks.run({"status", "ftGuard"}).exit == 0);
		hooks.run({"on", "ftGuard"});
		test.same("and not added twice", hooks.hooksAt("PreToolUse"), Json::list({"mine.sh", "ftGuard"}));
		hooks.run({"off"});
		test.same("a hook of the owner's and those of leanft stay", hooks.settings(), Json::parse(
			R"({"model":"x","hooks":{"PreToolUse":[{"matcher":"Bash","hooks":[{"type":"command","command":"mine.sh"}]}],)"
			R"("Stop":[{"hooks":[{"type":"command","command":"/x/leanft hook doneGate tests.php"}]}]}})").value);
		const Strings copies = files::matching(hooks.checks.homeFolder() + "/.claude/settings.json.bak-ft-hook-*");
		if(copies.size() != 2) test.stop("not a copy each time: " + text::join(" ", copies));
		test.same("the first copy holds the settings as they were", files::read(copies[0]).value_or(""), own);
	}

	void entriesOfAnotherShape(testCase& test) {
		const hookSwitches hooks(test);
		const std::string odd = R"({"hooks":{"PreToolUse":[{"matcher":"Bash","hooks":{"type":"command","command":"x"}},)"
			R"({"matcher":"Bash"},"text",7]}})";
		hooks.write(odd);
		hooks.run({"on", "ftGuard"});
		test.same("entries of a shape there is not stay when one is added",
			hooks.settings()["hooks"]["PreToolUse"].size(), 5);
		hooks.run({"off"});
		test.same("and when it goes", hooks.settings(), Json::parse(odd).value);
	}

	void aFolderWithAnEqualsSign(testCase& test) {
		const hookSwitches hooks(test);
		const std::string program = test.pathOf("a=b/ft-hook");
		test.makeFolder("a=b");
		if(!files::copy(builtPrograms::path("ft-hook"), program) || !files::setMode(program, 0755)) {
			test.stop("cannot copy ft-hook: " + files::lastProblem());
		}
		programAnswer::of({program, "on", "ftGuard"});
		const programAnswer status = programAnswer::of({program, "status"});
		test.check("a program below a folder with = in its name is found", status.says("[x] ftGuard")
			&& !status.says("is not there"), status.all());
		hooks.write(R"({"hooks":{"PreToolUse":[{"hooks":[{"command":"A_1=x B+=y /gone/ft-hook ftGuard"}]}]}})");
		const programAnswer gone = hooks.run({"status"});
		test.check("settings of variables before a program are passed over", gone.says("/gone/ft-hook is not there"),
			gone.all());
	}

	void whatIsSaidOfTheGates(testCase& test) {
		const hookSwitches hooks(test);
		const programAnswer gate = hooks.run({"on", "cleanCodeGate"});
		test.check("cleanCodeGate needs the linter, which is told",
			gate.says("holds nothing without it: ft-hook on cleanCodeLint") && gate.says("costs money or quota"), gate.all());
		const programAnswer both = hooks.run({"on", "cleanCodeLint"});
		test.check("until both are on", !both.says("holds nothing without it"), both.all());
		hooks.run({"off"});
		const programAnswer guard = hooks.run({"on", "ftGuard"});
		test.check("a guard costs nothing", !guard.says("money"), guard.all());
	}

	// A hook that sends the session to tools it does not have helps nobody.
	void missingServer(testCase& test) {
		const hookSwitches hooks(test);
		const std::string words = "the server ftmcp is not registered";
		test.check("with every hook off nothing is said of the server", !hooks.run({"status"}).says(words));
		const programAnswer on = hooks.run({"on"});
		test.check("on says that there are no ft tools, and how to get them",
			on.exit == 0 && on.says(words) && on.says("claude mcp add --scope user ftmcp -- "), on.all());
		test.check("so does status", hooks.run({"status"}).says(words));
		test.write("home/.claude.json", R"({"mcpServers":{"ftmcp":{"command":"/x/ft-mcp"}}})");
		test.check("until it is registered", !hooks.run({"status"}).says(words));
	}

	void otherCalls(testCase& test) {
		const hookSwitches hooks(test);
		const programAnswer dry = hooks.run({"on", "--dry-run"});
		test.check("a dry run shows the settings and writes none", dry.exit == 0 && dry.says("nothing written")
			&& dry.says("settings.json would become:") && hooks.text().empty(), dry.all());
		test.makeFolder("one");
		hooks.run({"on", "searchGuard", "--project", test.pathOf("one")});
		test.check("a project has settings of its own",
			text::contains(test.read("one/.claude/settings.json"), "searchGuard") && hooks.text().empty());
		const programAnswer unknown = hooks.run({"on", "ftGard"});
		test.check("a name that is no hook is refused with those there are", unknown.exit == 2
			&& unknown.complains("no hook \"ftGard\"; there are: ftGuard, "), unknown.all());
		test.answers("an option there is not", hooks.run({"on", "--check", "x"}), 2,
			"ft-hook: there is no option --check; ft-hook --help lists them");
		test.answers("an option without its value", hooks.run({"on", "--project"}), 2, "ft-hook: --project needs a value");
		const programAnswer nowhere = hooks.run({"on", "--project", "nowhere"});
		test.check("a project that is not there is refused", nowhere.exit == 1
			&& nowhere.complains("ft-hook: no such folder: nowhere"), nowhere.all());
		const programAnswer version = hooks.run({"--version"});
		test.check("--version is the version of ft", version.exit == 0
			&& version.output == "ft-hook " + programVersion::text() + "\n", version.all());
		const programAnswer help = hooks.run({"help"});
		test.check("help tells of every hook", help.exit == 0 && help.says("ft-hook on ") && help.says("\n  cleanCodeGate "),
			help.all());
		hooks.write(R"({"hooks":{"PreToolUse":[{"hooks":[{"command":"/gone/ft-hook ftGuard"}]}]}})");
		const programAnswer gone = hooks.run({"status"});
		test.check("a hook whose program is gone is told", gone.says("/gone/ft-hook is not there"), gone.all());
	}

	const testGroup GROUP("hooks", {{"switches without a name", withoutAName}, {"switches by name", byName},
		{"where each hook is", whereEachHookIs}, {"the command written", theCommandWritten},
		{"entries of others", entriesOfOthers}, {"entries of another shape", entriesOfAnotherShape},
		{"a folder with an equals sign", aFolderWithAnEqualsSign},
		{"what is said of the gates", whatIsSaidOfTheGates},
		{"hooks without the server", missingServer},
		{"other calls of the switches", otherCalls}});
}
