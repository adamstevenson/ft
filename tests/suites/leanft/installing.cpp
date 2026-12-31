// leanft as a whole: what turning it on writes into Claude Code's settings, and that turning it off takes it out.
#include "hash.h"
#include "leanftHome.h"
#include "programVersion.h"
#include "regex.h"

namespace {
	const std::string USAGE = "leanft on     [piece...]";
	const std::string UNTIDY = R"({"model":"x",  "big": 12345678901234567890, "share": 1.50})";
	const std::string EDIT_TOOLS = "mcp__ftmcp__ft_batch|mcp__ftmcp__ft_write|mcp__ftmcp__ft_replace";
	const Strings FILE_TOOLS = {"Bash", "Read", "Grep", "Glob", "Edit", "Write", "NotebookEdit"};

	// Settings with things of their own, as Claude Code writes them.
	const std::string OWN_SETTINGS = R"JSON({
  "model": "opus[1m]",
  "agent": "reviewer",
  "zoom": 1.0,
  "big": 12345678901234567890,
  "path": "/a/é",
  "permissions": {
    "allow": [
      "Bash(git *)"
    ],
    "deny": [
      "Edit",
      "Write"
    ]
  },
  "hooks": {
    "PreToolUse": [
      {
        "matcher": "Bash",
        "hooks": [
          {
            "type": "command",
            "command": "php guard.php"
          }
        ]
      }
    ],
    "PostToolUse": [
      {
        "matcher": "Bash",
        "hooks": [
          {
            "type": "command",
            "command": "php guard.php"
          }
        ]
      }
    ]
  }
}
)JSON";

	// A hook of the owner's, and the entry that runs it.
	Json ownHook() {
		return Json::object({{"type", "command"}, {"command", "php guard.php"}});
	}

	Json ownEntry() {
		return Json::object({{"matcher", "Bash"}, {"hooks", Json::list({ownHook()})}});
	}

	std::string modeOf(const std::string& path) {
		const auto status = files::status(path);
		if(!status) return "none";
		return text::format("%o", status->st_mode & 0777U);
	}

	void nothingToTakeOut(testCase& test) {
		const leanftHome leanft(test);
		const auto [exit, said] = leanft.run({"off"});
		test.same("in a home without it", Json::list({exit, said}), Json::list({0, "leanft (global): nothing to turn off"}));
		leanft.write(UNTIDY);
		leanft.run({"uninstall"});
		test.same("settings with nothing of leanft in them are not written anew",
			Json::list({leanft.settingsText(), leanft.backups()}), Json::list({UNTIDY, Json::list()}));
	}

	void argumentsRefused(testCase& test) {
		const leanftHome leanft(test);
		leanft.write(UNTIDY);
		for(const std::string option : {"--model", "--check", "--tools", "--project"}) {
			const auto [exit, said] = leanft.run({"on", option, "--dry-run"});
			test.check("no option is the value of another: " + option + " --dry-run",
				exit == 2 && text::contains(said, "leanft: " + option + " needs a value")
					&& leanft.settingsText() == UNTIDY, said);
		}
		const auto alone = leanft.run({});
		test.check("without arguments it says how it is used", alone.exit == 2 && alone.hasAll({USAGE}), alone.said);
		const std::vector<std::pair<Strings, std::string>> refused = {
			{{"bogus"}, "leanft: \"bogus\" is none of on, off and status; leanft --help"},
			{{"on", "--what"}, "leanft: there is no option --what; leanft --help lists them"},
			{{"on", "--what=x"}, "leanft: there is no option --what; "},
			{{"on", "--model"}, "leanft: --model needs a value"},
			{{"status", "--project="}, "leanft: --project needs a folder"},
			{{"on", "chek"}, "there is no piece \"chek\"; there are: agent, check, gate, allow, deny, helper"},
			{{"off", "--model", "x"}, "--model belongs to \"leanft on\""},
			{{"on", "--tools", "mcp__github, not a tool"}, "\"not a tool\" is no name of a tool"},
			{{"on", "--model", "a b"}, "is no name of a model"}};
		for(const auto& [arguments, words] : refused) {
			const auto [exit, said] = leanft.run(arguments);
			test.check("refused in words: leanft " + text::join(" ", arguments),
				exit == 2 && text::contains(said, words) && leanft.settingsText() == UNTIDY, said);
		}
		const auto missing = leanft.run({"on", "--project", "nowhere"});
		test.check("so is a project that is not there", missing.exit == 1 && missing.hasAll({"leanft: no such folder: nowhere"}),
			missing.said);
		test.same("a hook of no such name does not exit 2, which would hold a session",
			leanft.run({"hook", "bogus"}).exit, 1);
		const auto version = leanft.run({"--version"});
		test.check("--version is the version of ft", version.exit == 0
			&& text::trim(version.said) == "leanft " + programVersion::text(), version.said);
		const auto help = leanft.run({"help"});
		test.check("help tells of every piece and option", help.exit == 0 && help.hasAll({USAGE, "\n  agent ", "\n  check ",
			"\n  gate ", "\n  allow ", "\n  deny ", "\n  helper ",
			"--check", "--tools", "--model", "--ft-only", "--sandbox"}), help.said);
	}

	void copiesOfTheSettings(testCase& test) {
		const leanftHome leanft(test);
		const std::string path = leanft.folder() + "/.claude/settings.json";
		leanft.write(UNTIDY);
		files::setMode(path, 0600);
		const std::string installed = leanft.run({"on"}).said;
		const Strings copies = leanft.backups();
		std::string first = "none";
		if(!copies.empty()) first = copies[0];
		test.check("on names the copy it made",
			copies.size() == 1 && text::contains(installed, "the settings as they were: " + first), installed);
		test.same("which only its owner can read, and so the settings", Json::list({modeOf(first), modeOf(path)}),
			Json::list({"600", "600"}));
		leanft.run({"on"});
		test.same("a call that changes nothing makes no copy", leanft.backups().size(), 1);
		const auto removed = leanft.run({"off"});
		leanft.run({"on"});
		test.check("off says what it took out", removed.hasAll({"leanft (global): off: agent, check, gate, allow, deny\n",
			"removed: " + leanft.folder() + "/.claude/agents/lean-ft.md\n", "as they were: "}), removed.said);
		test.same("each run makes a copy of its own, also within a second",
			Json::list({leanft.backups().size(), files::read(first).value_or("")}), Json::list({3, UNTIDY}));
		test.same("and leaves no temporary file", files::matching(leanft.folder() + "/.claude/.settings*").size(), 0);
	}

	void settingsThatAreALink(testCase& test) {
		const leanftHome leanft(test);
		test.write("dotfiles/claude.json", UNTIDY);
		test.makeLink(test.pathOf("dotfiles/claude.json"), "home/.claude/settings.json");
		leanft.run({"on", "allow"});
		test.check("a link stays one, and the file it leads to is written",
			files::isLink(leanft.folder() + "/.claude/settings.json")
				&& text::contains(test.read("dotfiles/claude.json"), "mcp__ftmcp"), test.read("dotfiles/claude.json"));
	}

	void settingsThatCannotBeWritten(testCase& test) {
		const leanftHome leanft(test);
		leanft.write(UNTIDY);
		const std::string folder = leanft.folder() + "/.claude";
		files::setMode(folder, 0500);
		const auto [exit, said] = leanft.run({"on", "allow"});
		files::setMode(folder, 0700);
		if(files::isFile(folder + "/leanft.json")) return;
		test.check("a folder that takes no file is told, and the settings stay",
			exit == 1 && text::contains(said, "Permission denied") && leanft.settingsText() == UNTIDY, said);
	}

	void noSettingsToCopy(testCase& test) {
		const leanftHome leanft(test);
		const auto [exit, said] = leanft.run({"on"});
		test.check("without settings there is no copy to name", exit == 0 && !text::contains(said, "as they were"), said);
	}

	void aDryRun(testCase& test) {
		const leanftHome leanft(test);
		leanft.write(OWN_SETTINGS);
		const auto status = leanft.run({"status"});
		test.check("status says that nothing is on", status.exit == 1 && !status.hasAll({"[x]"})
			&& status.hasAll({"[ ] the MCP server ftmcp", "claude mcp add --scope user ftmcp -- "}), status.said);
		const auto dry = leanft.run({"on", "--dry-run"});
		test.check("a dry run shows both files", dry.exit == 0
			&& dry.hasAll({"nothing written", "lean-ft.md would be:", "settings.json would become:"}), dry.said);
		test.same("and writes neither", Json::list({leanft.settingsText(), leanft.agent(), leanft.record()}),
			Json::list({OWN_SETTINGS, "", nullptr}));
	}

	void whatOnWrites(testCase& test) {
		const leanftHome leanft(test);
		leanft.write(OWN_SETTINGS);
		const auto on = leanft.run({"on", "--model", "sonnet", "--check", "checks.php"});
		test.check("on says what it did", on.exit == 0
			&& on.hasAll({"leanft (global): on: agent, check, gate, allow, deny", ", sonnet, ", "check: checks.php"}), on.said);
		const std::string agent = leanft.agent();
		test.check("the agent has the model", text::contains(agent, "\nmodel: sonnet\n"), agent);
		test.check("and no list of tools, since the session keeps all", !text::contains(agent, "\ntools: "), agent);
		test.check("nor a placeholder", !text::contains(agent, "{{"), agent);

		const Json settings = leanft.settings();
		const Json hooks = settings["hooks"];
		const Json permissions = settings["permissions"];
		const bool hasBoth = hooks["PostToolUse"].size() == 2 && hooks["Stop"].size() == 1;
		if(!hasBoth) test.stop("its hooks were not added: " + settings.plain());
		test.same("the settings name the agent", settings["agent"], "lean-ft");
		test.same("and keep what they had",
			Json::list({settings["model"], settings["path"], hooks["PreToolUse"], hooks["PostToolUse"].at(0)}),
			Json::list({"opus[1m]", "/a/é", Json::list({ownEntry()}), ownEntry()}));
		test.same("the file tools are denied, each once", permissions["deny"],
			Json::list({"Edit", "Write", "Bash", "Read", "Grep", "Glob", "NotebookEdit"}));
		test.same("the ft tools are allowed", permissions["allow"], Json::list({"Bash(git *)", "mcp__ftmcp"}));
		test.same("what was not there before is remembered, with the choices", leanft.record(),
			Json::object({{"agent_before", "reviewer"}, {"agent_hash", hash::ofText(agent, "sha256")},
				{"allow_added", Json::list({"mcp__ftmcp"})},
				{"deny_added", Json::list({"Bash", "Read", "Grep", "Glob", "NotebookEdit"})}, {"model", "sonnet"},
				{"check", "checks.php"}, {"tools", Json::list()}, {"ft_only", false}, {"sandbox", false},
				{"program", leanft.program()}}));

		const std::string quoted = "'" + leanft.program() + "'";
		const Json autoCheck = Json::object({{"type", "command"}, {"command", quoted + " hook autoCheck 'checks.php'"},
			{"timeout", 150}, {"statusMessage", "auto-check"}});
		test.same("the check runs after each edit", hooks["PostToolUse"].at(1),
			Json::object({{"matcher", EDIT_TOOLS}, {"hooks", Json::list({autoCheck})}}));
		test.same("and when a turn ends", hooks["Stop"].at(0)["hooks"].at(0)["command"],
			quoted + " hook doneGate 'checks.php'");
		Strings copies;
		for(const std::string& backup : leanft.backups()) copies.push_back(files::read(backup).value_or(""));
		test.same("the settings as they were stand beside them", copies, Json::list({OWN_SETTINGS}));
	}

	void onAgainAndOff(testCase& test) {
		const leanftHome leanft(test);
		leanft.write(OWN_SETTINGS);
		leanft.run({"on", "--model", "sonnet", "--check", "checks.php"});
		leanft.run({"on", "--model", "", "--check=npm test"});
		const Json settings = leanft.settings();
		const Json hooks = settings["hooks"];
		const Json permissions = settings["permissions"];
		test.same("on a second time adds nothing twice", Json::list({hooks["PostToolUse"].size(), hooks["Stop"].size(),
			permissions["allow"].size(), permissions["deny"].size()}), Json::list({2, 1, 2, 7}));
		test.check("an empty value takes the model back", !text::contains(leanft.agent(), "\nmodel: "), leanft.agent());
		test.check("and a new check takes the place of the old one",
			text::endsWith(leanft.commandAt("Stop"), "doneGate 'npm test'"), leanft.commandAt("Stop"));

		leanft.registerServer();
		const auto status = leanft.run({"status"});
		test.check("status shows every piece of the session, and how the server is registered", status.exit == 0
			&& !regex::matches(R"(~\[ \] (?!helper )~)", status.said)
			&& status.hasAll({"[x] the MCP server ftmcp is registered (stdio)"}), status.said);
		const auto dry = leanft.run({"off", "--dry-run"});
		test.check("a dry run takes nothing out", dry.exit == 0 && dry.hasAll({"would be removed", "would become"})
			&& leanft.settings() == settings && !leanft.agent().empty(), dry.said);
		leanft.run({"off"});
		test.same("off leaves the settings as they were before, the agent among them", leanft.settingsText(), OWN_SETTINGS);
		test.same("and none of its own files", Json::list({leanft.agent(), leanft.record()}), Json::list({"", nullptr}));
	}

	void permissionsThatWereThere(testCase& test) {
		const leanftHome leanft(test);
		const Json allowed = Json::object({{"permissions", Json::object({{"allow", Json::list({"mcp__ftmcp"})},
			{"deny", Json::list({"Bash"})}})}});
		leanft.write(allowed.plain());
		for(const char* action : {"on", "on"}) leanft.run({action});
		const auto off = leanft.run({"off"});
		test.same("a permission that was there before stays", leanft.settings(), allowed);
		test.check("and off says so", off.hasAll({"allow stays: its permissions were not added by leanft"}), off.said);

		leanft.run({"on"});
		Json fewer = leanft.settings();
		if(fewer["permissions"]["deny"].size() == 0) test.stop("nothing is denied: " + fewer.plain());
		fewer["permissions"]["deny"].items().pop_back();
		leanft.write(fewer.plain());
		const auto status = leanft.run({"status", "deny"});
		test.check("deny with a file tool less is not on, and the tool is named", status.exit == 1
			&& status.hasAll({"[ ] deny", "not denied: NotebookEdit"}), status.said);
	}

	void aHookInACommandOfTheOwner(testCase& test) {
		const leanftHome leanft(test);
		const std::string command = "/my/own.sh; " + leanft.program() + " hook doneGate 'npm test'; /my/after.sh";
		const Json hook = Json::object({{"type", "command"}, {"command", command}});
		const Json entry = Json::object({{"hooks", Json::list({hook})}});
		const Json own = Json::object({{"hooks", Json::object({{"Stop", Json::list({entry})}})}});
		leanft.write(own.plain());
		const auto [exit, said] = leanft.run({"off"});
		test.same("a command that does more than run the gate stays", leanft.settings(), own);
		test.check("and off fails and shows it", exit == 1
			&& text::contains(said, "gate stays on, as this command of yours") && text::contains(said, command), said);
	}

	// Settings with these commands after an edit, an entry each.
	Json checksIn(const Strings& commands) {
		Json entries = Json::list();
		for(const std::string& command : commands) {
			const Json hook = Json::object({{"type", "command"}, {"command", command}});
			entries.push(Json::object({{"matcher", EDIT_TOOLS}, {"hooks", Json::list({hook})}}));
		}
		return Json::object({{"hooks", Json::object({{"PostToolUse", entries}})}});
	}

	void aCheckForACommandOfTheOwner(testCase& test) {
		const leanftHome leanft(test);
		const std::string command = leanft.program() + " hook autoCheck tests.php; /my/work.sh";
		const Json own = checksIn({command});
		leanft.write(own.plain());
		const auto on = leanft.run({"on", "check", "--check", "npm test"});
		test.check("on shows the command and says that the chosen check does not run", on.exit == 0
			&& on.hasAll({"check is on in a command of yours", "--check was not applied", command})
			&& !on.hasAll({"npm test"}), on.said);
		test.same("it stays as it is", leanft.settings(), own);
		const std::string record = leanft.record().plain();
		test.check("and no later call finds a check that never ran", !text::contains(record, "npm test"), record);
		const auto status = leanft.run({"status", "check"});
		test.check("status names the check it runs", status.exit == 0
			&& status.hasAll({"tests.php in a project that has one", "in a command of yours: " + command}),
			status.said);
		leanft.run({"on", "check", "gate", "--check", "npm test"});
		test.check("a hook beside it takes the check", text::endsWith(leanft.commandAt("Stop"), "doneGate 'npm test'")
			&& leanft.record()["check"] == "npm test", leanft.settingsText());
	}

	void aCheckThatIsGone(testCase& test) {
		const leanftHome leanft(test);
		leanft.write(checksIn({"/gone/leanft hook autoCheck tests.php; /my/work.sh"}).plain());
		const auto status = leanft.run({"status", "check"});
		test.check("on would not mend a command of the owner's, so it is not advised",
			status.hasAll({"/gone/leanft is not there; change it by hand"}) && !status.hasAll({"names this program"}),
			status.said);
	}

	void aPlainHookAndASharedOne(testCase& test) {
		const leanftHome leanft(test);
		const std::string shared = leanft.program() + " hook autoCheck tests.php; /my/work.sh";
		leanft.write(checksIn({leanft.program() + " hook autoCheck tests.php", shared}).plain());
		const auto off = leanft.run({"off", "check"});
		test.same("the plain one goes", leanft.settings(), checksIn({shared}));
		test.check("and off tells of both", off.exit == 1
			&& off.hasAll({"off: check", "take it out by hand: " + shared}), off.said);
	}

	void aProgramHandedTheCheck(testCase& test) {
		const leanftHome leanft(test);
		const std::string command = "/my/wrapper.sh " + leanft.program() + " hook autoCheck tests.php";
		leanft.write(checksIn({command}).plain());
		const auto on = leanft.run({"on", "check"});
		test.check("on leaves a wrapper of the owner's and shows it", on.exit == 0 && leanft.settings() == checksIn({command})
			&& on.hasAll({"check is on in a command of yours", command}), on.said);
		const auto off = leanft.run({"off"});
		test.check("so does off", off.exit == 1 && leanft.settings() == checksIn({command})
			&& off.hasAll({"take it out by hand: " + command}), off.said);
	}

	void aPlainHookRenewedBesideASharedOne(testCase& test) {
		const leanftHome leanft(test);
		const std::string shared = leanft.program() + " hook autoCheck tests.php; /my/work.sh";
		leanft.write(checksIn({"/gone/leanft hook autoCheck tests.php", shared}).plain());
		const auto on = leanft.run({"on", "check", "--check", "npm test"});
		const std::string settings = leanft.settingsText();
		test.check("on renews the plain one with the new check, and keeps the other", on.exit == 0
			&& !text::contains(settings, "/gone/") && text::contains(settings, "autoCheck 'npm test'")
			&& text::contains(settings, shared), settings);
		test.check("it tells of both", on.hasAll({"check: npm test", "--check was not applied to it: " + shared}), on.said);
		test.same("and the check is kept", leanft.record()["check"], "npm test");
		const auto status = leanft.run({"status", "check"});
		test.check("status shows both", status.hasAll({"npm test", "in a command of yours: " + shared})
			&& !status.hasAll({"is not there"}), status.said);
	}

	// As the first version left it, whose record names no program.
	void anOlderRecordOfAnotherLeanft(testCase& test) {
		const leanftHome leanft(test);
		test.write("own/leanft", "#!/bin/sh\n", 0755);
		leanft.run({"on"});
		Json record = leanft.record();
		record.fields().erase("program");
		test.write("home/.claude/leanft.json", record.plain());
		const Json settings = leanft.settings();
		const std::string agent = leanft.agent();
		auto off = leanft.run({"off", "--calling", test.pathOf("own/leanft")});
		test.check("the hooks tell whose it is, and all of it stays", off.exit == 0 && leanft.settings() == settings
			&& leanft.record() == record && leanft.agent() == agent
			&& off.hasAll({"as another program did that: " + leanft.program()}), off.said);
		off = leanft.run({"off", "--calling", leanft.program()});
		test.check("its own program takes it out", off.exit == 0 && leanft.settings() == Json::object()
			&& leanft.record().isNull() && leanft.agent().empty(), off.said);
	}

	void anotherLeanft(testCase& test) {
		const leanftHome leanft(test);
		const std::string own = test.pathOf("own/leanft");
		test.write("own/leanft", "#!/bin/sh\n", 0755);
		leanft.run({"on", "agent", "check", "gate", "allow", "deny", "helper"});
		const Json settings = leanft.settings();
		const Json record = leanft.record();
		const std::string agent = leanft.agent();
		auto off = leanft.run({"off", "--calling", own});
		test.check("what the other one added stays, and off says whose it is", off.exit == 0
			&& off.hasAll({"nothing to turn off", "what else leanft added stays, as another program did that: ",
				"check stays, as this command calls another program: ", leanft.program()}), off.said);
		test.check("all of it", leanft.settings() == settings && leanft.record() == record && leanft.agent() == agent);

		Json both = settings;
		both["hooks"]["PostToolUse"].push(checksIn({own + " hook autoCheck my.php"})["hooks"]["PostToolUse"].at(0));
		leanft.write(both.plain());
		leanft.run({"off", "--calling", own});
		test.same("a hook of its own goes", leanft.settings(), settings);

		off = leanft.run({"off", "--calling", leanft.program()});
		test.check("and everything when it is this one's", off.exit == 0 && leanft.settings() == Json::object()
			&& leanft.record().isNull() && leanft.agent().empty(), off.said);
		test.check("on has no such option", leanft.run({"on", "--calling", own}).hasAll({"--calling belongs to"}));
	}

	void hooksThatWereThere(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on", "check", "gate"});
		Json settings = leanft.settings();
		for(const char* event : {"PostToolUse", "Stop"}) {
			Json& entries = settings["hooks"][event];
			if(entries.size() == 0) test.stop("no hook was installed: " + settings.plain());
			entries.items()[0]["hooks"].push(ownHook());
		}
		leanft.write(settings.plain());
		leanft.run({"off"});
		const Json own = Json::list({ownHook()});
		test.same("a hook of the owner's in the same entry stays", leanft.settings(), Json::object({{"hooks", Json::object({
			{"PostToolUse", Json::list({Json::object({{"matcher", EDIT_TOOLS}, {"hooks", own}})})},
			{"Stop", Json::list({Json::object({{"hooks", own}})})}})}}));
	}

	// What the versions before the pieces wrote.
	void olderInstallations(testCase& test) {
		const leanftHome leanft(test);
		const std::string phpHooks = R"({"hooks":{"PostToolUse":[{"hooks":[{"command":"php /t/loop-cc-hook.php my.php"}]}],)"
			R"("Stop":[{"hooks":[{"command":"php /t/loop-cc-stop-hook.php my.php"}]}]}})";
		leanft.write(phpHooks);
		const auto shown = leanft.run({"status"});
		test.check("its PHP hooks are shown", shown.exit == 0 && shown.hasAll({"[x] check", "[x] gate",
			"a hook of an older leanft; leanft on check renews it"}), shown.said);
		leanft.run({"on", "gate"});
		test.check("one gives way to the new one, which runs the same check",
			text::endsWith(leanft.commandAt("Stop"), "doneGate 'my.php'")
				&& text::contains(leanft.commandAt("PostToolUse"), "loop-cc-hook.php"), leanft.settingsText());
		leanft.run({"off"});
		test.same("and both go", leanft.settings(), Json::object());

		const Json old = Json::object({{"agent", "lean-ft"}, {"permissions", Json::object({
			{"allow", Json::list({"WebFetch", "mcp__ftmcp", "mcp__other"})}})}});
		const auto install = [&]() {
			leanft.write(old.plain());
			test.write("home/.claude/agents/lean-ft.md", "---\nname: lean-ft\ntools: ToolSearch, mcp__ftmcp__ft_show\n"
				"model: some-model\n---\n\nText.\n");
			test.write("home/.claude/leanft.json", R"({"allow_added":["mcp__ftmcp","mcp__other"],"deny_added":[]})");
		};
		install();
		const auto listed = leanft.run({"status"});
		test.check("an agent that lists its tools is shown as one", listed.hasAll({"some-model, only the tools it lists"}),
			listed.said);
		leanft.run({"off"});
		test.same("its record says what to take out", leanft.settings(),
			Json::object({{"permissions", Json::object({{"allow", Json::list({"WebFetch"})}})}}));
		install();
		leanft.run({"on"});
		test.check("turned on again it lists the tools the server has, and has no model it was not given",
			text::contains(leanft.agent(), "mcp__ftmcp__ft_batch") && !text::contains(leanft.agent(), "\nmodel: "),
			leanft.agent());
		test.check("and denies nothing", leanft.settings()["permissions"]["deny"].isNull(), leanft.settingsText());
		leanft.run({"off"});
		test.same("and goes as a whole", leanft.settings(),
			Json::object({{"permissions", Json::object({{"allow", Json::list({"WebFetch"})}})}}));
	}

	void brokenSettings(testCase& test) {
		const leanftHome leanft(test);
		const std::vector<std::pair<std::string, std::string>> broken = {
			{R"({"broken)", "is not valid JSON for settings, so it stays as it is: line 1, column 2: "},
			{"[]", "is not valid JSON"}, {R"({"hooks":[]})", "hooks is no object"},
			{R"({"hooks":{"Stop":{}}})", "hooks.Stop is no list"}, {R"({"permissions":{"deny":"Bash"}})", "deny is no list"}};
		for(const auto& [settings, words] : broken) {
			leanft.write(settings);
			const auto [exit, said] = leanft.run({"on"});
			test.check("refused and left alone: " + settings,
				exit == 1 && text::contains(said, words) && leanft.settingsText() == settings, said);
		}
		test.same("no agent is written then", leanft.agent(), "");
	}

	// Taken for none, a damaged record would leave the tools denied for ever.
	void aRecordThatCannotBeRead(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on"});
		const std::string settings = leanft.settingsText();
		for(const std::string damaged : {"{ damaged", "[]", ""}) {
			test.write("home/.claude/leanft.json", damaged);
			for(const std::string action : {"on", "off", "status"}) {
				const auto [exit, said] = leanft.run({action});
				test.check(action + " is refused with the record '" + damaged + "'", exit == 1
					&& text::contains(said, "leanft.json cannot be read") && leanft.settingsText() == settings
					&& test.read("home/.claude/leanft.json") == damaged && !leanft.agent().empty(), said);
			}
		}
		files::removeFile(leanft.folder() + "/.claude/leanft.json");
		files::removeFile(leanft.folder() + "/.claude/agents/lean-ft.md");
		test.makeFolder("home/.claude/agents/lean-ft.md");
		const auto [exit, said] = leanft.run({"on"});
		test.check("and so with an agent's file that cannot be", exit == 1 && text::contains(said, "lean-ft.md cannot be read"),
			said);
	}

	void rulesInTheAgentsFile(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on"});
		leanft.run({"on", "--model", "sonnet"});
		test.same("leanft's own text needs no copy", leanft.agentCopies(), Json::list());
		const std::string own = leanft.agent() + "A rule of the user's.\n";
		test.write("home/.claude/agents/lean-ft.md", own);
		const auto dry = leanft.run({"on", "--dry-run"});
		test.check("a dry run tells of the copy and makes none", dry.hasAll({"a copy of ", " would be made"})
			&& leanft.agentCopies().empty() && leanft.agent() == own, dry.said);
		for(const std::string action : {"on", "off"}) {
			test.write("home/.claude/agents/lean-ft.md", own);
			const std::size_t before = leanft.agentCopies().size();
			const auto [exit, said] = leanft.run({action});
			const Strings copies = leanft.agentCopies();
			test.check(action + " keeps a copy of a file with rules of the user's and says where", exit == 0
				&& copies.size() == before + 1 && files::read(copies.back()) == own && leanft.agent() != own
				&& text::contains(said, "so a copy is kept: "), said);
		}
	}

	void startedThroughALink(testCase& test) {
		const leanftHome leanft(test);
		test.makeLink(leanft.program(), "linked");
		const std::string said = programAnswer::of({test.pathOf("linked"), "on", "--dry-run"}).all();
		test.check("through a link it names itself", text::contains(said, "'" + leanft.program() + "' hook autoCheck"), said);
	}

	void aFolderClaudeCodeWasMovedTo(testCase& test) {
		const leanftHome leanft(test);
		test.makeFolder("moved");
		testEnvironment::set("CLAUDE_CONFIG_DIR", test.pathOf("moved"));
		leanft.run({"on"});
		test.check("CLAUDE_CONFIG_DIR is where the settings are", files::isFile(test.pathOf("moved/settings.json"))
			&& files::isFile(test.pathOf("moved/agents/lean-ft.md")) && leanft.settingsText().empty());
	}

	const testGroup GROUP("leanft", {{"nothing to take out", nothingToTakeOut}, {"arguments refused", argumentsRefused},
		{"copies of the settings", copiesOfTheSettings}, {"settings that are a link", settingsThatAreALink},
		{"settings that cannot be written", settingsThatCannotBeWritten}, {"no settings to copy", noSettingsToCopy},
		{"a dry run", aDryRun}, {"what on writes", whatOnWrites}, {"on again and off", onAgainAndOff},
		{"permissions that were there", permissionsThatWereThere}, {"hooks that were there", hooksThatWereThere},
		{"a hook in a command of the owner", aHookInACommandOfTheOwner},
		{"a check for a command of the owner", aCheckForACommandOfTheOwner}, {"a check that is gone", aCheckThatIsGone},
		{"a plain hook and a shared one", aPlainHookAndASharedOne}, {"another leanft", anotherLeanft},
		{"a program handed the check", aProgramHandedTheCheck},
		{"a plain hook renewed beside a shared one", aPlainHookRenewedBesideASharedOne},
		{"an older record of another leanft", anOlderRecordOfAnotherLeanft},
		{"older installations", olderInstallations}, {"broken settings", brokenSettings},
		{"a record that cannot be read", aRecordThatCannotBeRead}, {"rules in the agent's file", rulesInTheAgentsFile},
		{"started through a link", startedThroughALink}, {"a moved folder", aFolderClaudeCodeWasMovedTo}});
}
