// leanft piece by piece: each can be on alone, follows its own options, and is told apart from the others.
#include "leanftHome.h"
#include "regex.h"

namespace {
	const Strings PIECES = {"agent", "check", "gate", "allow", "deny"};

	Strings without(const Strings& names, const std::string& left) {
		Strings kept;
		for(const std::string& name : names) {
			if(name != left) kept.push_back(name);
		}
		return kept;
	}

	void eachAlone(testCase& test) {
		const leanftHome leanft(test);
		for(const std::string& name : PIECES) {
			leanft.run({"on", name});
			test.same(name + " alone is on", leanft.on(), Json::list({name}));
			test.check("leanft status " + name + " exits 0", leanft.run({"status", name}).exit == 0);
			leanft.run({"off", name});
			test.same("off again it leaves the settings empty: " + name, leanft.settings(), Json::object());
			test.same("and nothing of its own: " + name, Json::list({leanft.agent(), leanft.record()}),
				Json::list({"", nullptr}));
		}
	}

	void allButOne(testCase& test) {
		const leanftHome leanft(test);
		for(const std::string& name : PIECES) {
			leanft.run({"on"});
			const auto off = leanft.run({"off", name});
			test.same("the others stay on without " + name, leanft.on(), Json(without(PIECES, name)));
			test.check("status of all exits 0 then, and of " + name + " alone 1",
				leanft.run({"status"}).exit == 0 && leanft.run({"status", name}).exit == 1);
			test.check("off names " + name, off.hasAll({"leanft (global): off: " + name}), off.said);
		}
	}

	void severalAtOnce(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on", "gate", "check"});
		test.same("two pieces in one call", leanft.on(), Json::list({"check", "gate"}));
		leanft.run({"on", "allow"});
		test.same("on adds to those that are on", leanft.on(), Json::list({"check", "gate", "allow"}));
		leanft.run({"off", "gate", "allow"});
		test.same("off takes these alone", leanft.on(), Json::list({"check"}));
	}

	void theChoicesAreKept(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on", "check", "--check", "npm test", "--model", "sonnet"});
		leanft.run({"on", "gate", "agent"});
		test.check("a check given once serves the gate too",
			text::endsWith(leanft.commandAt("Stop"), "doneGate 'npm test'"), leanft.commandAt("Stop"));
		test.check("and a model the agent", text::contains(leanft.agent(), "\nmodel: sonnet\n"), leanft.agent());
		leanft.run({"on", "gate", "--check", "make check"});
		test.check("a new check is followed by the piece that is on already",
			text::endsWith(leanft.commandAt("PostToolUse"), "autoCheck 'make check'"), leanft.commandAt("PostToolUse"));
		const std::string agent = leanft.agent() + "\nMy own words.\n";
		test.write("home/.claude/agents/lean-ft.md", agent);
		leanft.run({"on", "deny", "--check", "tests.php"});
		test.same("an agent somebody has edited is not written for an option it has no use for", leanft.agent(), agent);
		leanft.run({"off"});
		leanft.run({"on", "check"});
		test.check("off forgets them", text::endsWith(leanft.commandAt("PostToolUse"), "autoCheck 'tests.php'"),
			leanft.commandAt("PostToolUse"));
	}

	void otherTools(testCase& test) {
		const leanftHome leanft(test);
		const auto permissions = [&](const std::string& kind) {
			const Json settings = leanft.settings();
			return settings["permissions"][kind];
		};
		leanft.run({"on", "allow", "--tools", "mcp__github, WebFetch"});
		test.same("they are allowed", permissions("allow"), Json::list({"mcp__ftmcp", "mcp__github", "WebFetch"}));
		leanft.run({"on", "agent", "--ft-only"});
		const auto line = regex::first("~^tools: (.*)$~m", leanft.agent());
		test.check("and kept for an agent that lists its tools",
			line && text::endsWith((*line)[1], ", mcp__github, WebFetch"), leanft.agent());
		leanft.run({"on", "agent", "--tools", "WebFetch,Bash"});
		test.same("those left out later go from both", permissions("allow"), Json::list({"mcp__ftmcp", "WebFetch", "Bash"}));
		test.check("the agent too", !text::contains(leanft.agent(), "mcp__github"), leanft.agent());
		leanft.run({"on", "deny"});
		test.same("a tool asked for is not denied", permissions("deny"),
			Json::list({"Read", "Grep", "Glob", "Edit", "Write", "NotebookEdit"}));
		leanft.run({"on", "deny", "--tools", ""});
		test.same("until it is not asked for any more", permissions("deny"),
			Json::list({"Read", "Grep", "Glob", "Edit", "Write", "NotebookEdit", "Bash"}));
		test.same("nor allowed", permissions("allow"), Json::list({"mcp__ftmcp"}));
		leanft.run({"off"});
		test.same("all of them go in the end", leanft.settings(), Json::object());

		leanft.write(R"({"permissions":{"allow":["WebFetch"]}})");
		leanft.run({"on", "allow", "--tools", "WebFetch"});
		leanft.run({"on", "allow", "--tools", ""});
		test.same("one that was allowed before stays", permissions("allow"), Json::list({"WebFetch", "mcp__ftmcp"}));
	}

	// Those of the agent file's tools line.
	Strings toolsOf(const std::string& agent) {
		const auto line = regex::first("~^tools: (.*)$~m", agent);
		if(!line) return {""};
		return text::split(", ", (*line)[1]);
	}

	void anAgentThatListsItsTools(testCase& test) {
		const leanftHome leanft(test);
		test.makeFolder("one");
		const std::string one = test.pathOf("one");
		const auto agent = [&]() { return test.read("one/.claude/agents/lean-ft.md"); };
		const auto denied = [&]() {
			const Json settings = Json::parse(test.read("one/.claude/settings.json")).value;
			return settings["permissions"]["deny"];
		};
		const auto on = leanft.run({"on", "--project", one, "--ft-only"});
		test.check("a project has it in a folder of its own", on.exit == 0
			&& on.hasAll({"leanft (project " + one + "): on: agent, check, gate, allow\n", "trusted its folder"}), on.said);
		test.same("and the home has nothing", Json::list({leanft.settingsText(), leanft.agent()}), Json::list({"", ""}));

		const Strings tools = toolsOf(agent());
		const std::string request = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})" "\n";
		const Json listed = programAnswer::of({"ft-mcp"}, {.input = request}).json();
		Strings served = {"ToolSearch"};
		for(const Json& tool : listed["result"]["tools"].items()) served.push_back("mcp__ftmcp__" + tool["name"].text());
		test.same("its tools are ToolSearch and those the server on PATH lists", tools, served);
		test.check("and nothing is denied", denied().isNull(), denied().plain());
		leanft.run({"on", "--project", one});
		test.check("it stays so in later calls", text::contains(agent(), "\ntools: ") && denied().isNull(), agent());
		leanft.run({"on", "--project", one, "--all-tools"});
		test.check("until it is taken back", !text::contains(agent(), "\ntools: ") && denied().size() == 7, agent());
		leanft.run({"on", "--project", one, "--ft-only"});
		test.check("and the other way", text::contains(agent(), "\ntools: ") && denied().isNull(), agent());
		leanft.run({"off", "--project", one});
		test.same("a project that had no settings is left with empty ones", test.read("one/.claude/settings.json"), "{}\n");
	}

	void aServerThatDoesNotAnswer(testCase& test) {
		const leanftHome leanft(test);
		test.write("silent/ft-mcp", "#!/bin/sh\necho 'the settings are broken' >&2\nexit 1\n", 0755);
		testEnvironment::set("PATH", test.pathOf("silent") + ":" + process::environmentValue("PATH"));
		const auto plain = leanft.run({"on"});
		test.check("a server that does not answer is no matter to an agent that lists no tools", plain.exit == 0, plain.said);
		const auto listing = leanft.run({"on", "--ft-only"});
		test.check("one that lists them is refused, with what the server said", listing.exit == 1
			&& listing.hasAll({"silent/ft-mcp lists no tools", "the settings are broken"}), listing.said);
		testEnvironment::set("PATH", "/usr/bin:/bin");
		if(!process::find("ft-mcp").empty()) return;
		const auto none = leanft.run({"on", "--ft-only"});
		test.check("and so it is without a server", none.exit == 1
			&& none.hasAll({"neither on PATH nor beside leanft"}), none.said);
	}

	void whatOneNeedsOfAnother(testCase& test) {
		const leanftHome leanft(test);
		const std::vector<std::pair<Strings, std::string>> notes = {
			{{"deny"}, "with deny on no file tools at all. Register it: claude mcp add"},
			{{"deny"}, "deny without allow: "},
			{{"agent"}, "agent without deny: "},
			{{"check"}, "check without deny: "},
			{{"gate"}, "gate without check: "},
			{{"check", "--check", "npm test"}, "\"npm test\" runs with your rights and in no sandbox, in every project"}};
		for(const auto& [arguments, words] : notes) {
			Strings command = arguments;
			command.insert(command.begin(), "on");
			const auto on = leanft.run(command);
			test.check("leanft " + text::join(" ", command) + " says: " + words, on.hasAll({"note: ", words}), on.said);
			leanft.run({"off"});
		}
		leanft.registerServer();
		const auto whole = leanft.run({"on"});
		test.check("all of it, with the server registered, needs no word", !whole.hasAll({"note: "}), whole.said);
		test.write("settings.json", R"({"tools":{"off":["edit"]}})");
		testEnvironment::set("FT_CONFIG", test.pathOf("settings.json"));
		const auto unable = leanft.run({"on"});
		test.check("but with ft's editing tools off nothing can edit, which it says",
			unable.hasAll({"note: deny while the editing tools of ft are off"}), unable.said);
	}

	void theCheckOfOneProject(testCase& test) {
		const leanftHome leanft(test);
		leanft.registerServer();
		test.makeFolder("one");
		const std::string one = test.pathOf("one");
		const auto on = [&](const std::string& check) {
			return leanft.run({"on", "check", "--project", one, "--check", check});
		};
		test.check("a check the project does not have is told", on("run.sh").hasAll({one + " has no run.sh"}));
		test.write("one/run.sh", "exit 0\n");
		test.check("and one that cannot run", on("run.sh").hasAll({"run.sh is not executable"}));
		files::setMode(one + "/run.sh", 0755);
		test.check("one that can is not", !on("run.sh").hasAll({"cannot run"}));
	}

	void aServerOfTheProject(testCase& test) {
		const leanftHome leanft(test);
		test.write("one/.mcp.json", R"({"mcpServers":{"ftmcp":{"type":"http","url":"x"}}})");
		const auto status = leanft.run({"status", "--project", test.pathOf("one")});
		test.check("a server the project itself names counts", status.hasAll({"ftmcp is registered (http)"}), status.said);
		test.check("but not for the home", leanft.run({"status"}).hasAll({"[ ] the MCP server ftmcp"}));
	}

	void aHalfThatIsMissing(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on"});
		files::removeFile(leanft.folder() + "/.claude/agents/lean-ft.md");
		const auto agentless = leanft.run({"status", "agent"});
		test.check("an agent without its file is not on", agentless.exit == 1
			&& agentless.hasAll({"[ ] agent", "the settings name it, but "}), agentless.said);
		const std::string moved = test.pathOf("elsewhere");
		files::rename(leanft.program(), moved);
		const std::string said = programAnswer::of({moved, "status"}).all();
		test.check("a hook whose program was moved is told, with what renews it",
			text::contains(said, leanft.program() + " is not there; leanft on check names this program"), said);
		programAnswer::of({moved, "on"});
		test.check("which it does", text::contains(leanft.commandAt("Stop"), moved), leanft.commandAt("Stop"));
	}

	const testGroup GROUP("leanft", {{"each piece alone", eachAlone}, {"all but one piece", allButOne},
		{"several pieces at once", severalAtOnce}, {"the choices are kept", theChoicesAreKept}, {"other tools", otherTools},
		{"an agent that lists its tools", anAgentThatListsItsTools},
		{"a server that does not answer", aServerThatDoesNotAnswer},
		{"what one piece needs of another", whatOneNeedsOfAnother}, {"the check of one project", theCheckOfOneProject},
		{"a server of the project", aServerOfTheProject}, {"a half that is missing", aHalfThatIsMissing}});
}
