// leanft's helper: an agent file with hooks of its own, which leaves the session as it is, and how the hooks tell a
// helper from the session it works for.
#include "leanftHome.h"

namespace {
	const Strings SESSION_PIECES = {"agent", "check", "gate", "allow", "deny"};
	const std::string DENIED = "\ndisallowedTools: Bash, Read, Grep, Glob, Edit, Write, NotebookEdit\n";
	const std::string FAILING = "echo FAILED; exit 3";
	const Strings CHECK = {"autoCheck", FAILING};
	const Strings GATE = {"doneGate", FAILING};

	// The hooks the head of the agent file has, null for none.
	Json hooksIn(const std::string& agent) {
		for(const std::string& line : text::split("\n", agent)) {
			if(text::startsWith(line, "hooks: ")) return Json::parse(line.substr(7)).value;
		}
		return nullptr;
	}

	void theFileAlone(testCase& test) {
		const leanftHome leanft(test);
		const auto on = leanft.run({"on", "helper", "--check", "npm test"});
		test.check("on says where the file is and what it runs", on.exit == 0
			&& on.hasAll({"leanft (global): on: helper\n", "/.claude/agents/lean-ft.md, the model of the session, "
				"no built-in file tools; its check: npm test, "}), on.said);
		test.same("the settings are not written", leanft.settingsText(), "");
		test.same("it alone is on", leanft.on(), Json::list({"helper"}));
		test.check("and leanft status helper exits 0", leanft.run({"status", "helper"}).exit == 0);
		const std::string agent = leanft.agent();
		test.check("the built-in file tools are kept from the agent", text::contains(agent, DENIED), agent);
		test.check("which has no list of tools, and no placeholder",
			!text::contains(agent, "\ntools: ") && !text::contains(agent, "{{"), agent);

		const std::string program = "'" + leanft.program() + "'";
		const Json check = Json::object({{"type", "command"}, {"command", program + " hook autoCheck 'npm test'"},
			{"timeout", 150}, {"statusMessage", "auto-check"}});
		const Json gate = Json::object({{"type", "command"}, {"command", program + " hook doneGate 'npm test'"},
			{"timeout", 150}, {"statusMessage", "done-gate"}});
		test.same("its file runs the tests after each edit and when it ends", hooksIn(agent), Json::object({
			{"PostToolUse", Json::list({Json::object({
				{"matcher", "mcp__ftmcp__ft_batch|mcp__ftmcp__ft_write|mcp__ftmcp__ft_replace"},
				{"hooks", Json::list({check})}})})},
			{"Stop", Json::list({Json::object({{"hooks", Json::list({gate})}})})}}));
		leanft.run({"off", "helper"});
		test.same("off leaves nothing", Json::list({leanft.settingsText(), leanft.agent(), leanft.record()}),
			Json::list({"", "", nullptr}));
	}

	void besideTheSession(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on"});
		test.same("on without a name leaves it off", leanft.on(), Json(SESSION_PIECES));
		test.check("and the agent of the session has no hooks", hooksIn(leanft.agent()).isNull(), leanft.agent());
		leanft.run({"on", "helper"});
		const std::string agent = leanft.agent();
		leanft.run({"on"});
		test.same("on without a name leaves it on too", leanft.on().size(), 6);
		leanft.run({"off", "agent"});
		test.same("the agent goes from the settings, and the helper keeps the file",
			Json::list({leanft.settings()["agent"], leanft.agent()}), Json::list({nullptr, agent}));
		test.check("status does not take that for a half that is missing",
			!leanft.run({"status"}).hasAll({"the settings do not name it"}));

		leanft.run({"on", "agent"});
		test.write("home/.claude/agents/lean-ft.md", leanft.agent() + "\nhooks: my own words\n");
		leanft.run({"off", "helper"});
		test.same("the other way round the settings still name it", leanft.settings()["agent"], "lean-ft");
		test.check("and its file only loses what was the helper's", hooksIn(leanft.agent()).isNull()
			&& !text::contains(leanft.agent(), DENIED) && text::contains(leanft.agent(), "\nhooks: my own words\n"),
			leanft.agent());
		leanft.run({"on", "helper"});
		leanft.run({"off"});
		test.same("off without a name takes both", Json::list({leanft.settings(), leanft.agent()}),
			Json::list({Json::object(), ""}));
	}

	void itsOptions(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on", "helper", "--model", "sonnet"});
		leanft.run({"on", "allow", "--check", "make check", "--tools", "Bash"});
		const std::string agent = leanft.agent();
		test.check("a new check is followed by a helper that is on", text::endsWith(
			hooksIn(agent)["Stop"].at(0)["hooks"].at(0)["command"].text(), "doneGate 'make check'"), agent);
		test.check("a tool that was asked for is not kept from it",
			text::contains(agent, "\ndisallowedTools: Read, Grep, Glob, Edit, Write, NotebookEdit\n"), agent);
		test.check("and it keeps its model", text::contains(agent, "\nmodel: sonnet\n"), agent);
		leanft.run({"on", "helper", "--ft-only"});
		const std::string listing = leanft.agent();
		test.check("one that lists its tools has none kept from it",
			text::contains(listing, "\ntools: ToolSearch, mcp__ftmcp__")
			&& !text::contains(listing, "\ndisallowedTools: ") && !hooksIn(listing).isNull(), listing);
	}

	void whatToKnowOfIt(testCase& test) {
		const leanftHome leanft(test);
		leanft.registerServer();
		const auto alone = leanft.run({"on", "helper"});
		test.check("without allow Claude Code asks", alone.hasAll({"note: helper without allow: "}), alone.said);
		const auto allowed = leanft.run({"on", "allow"});
		test.check("with it there is nothing to say", !allowed.hasAll({"note: "}), allowed.said);
		const auto shared = leanft.run({"on", "agent"});
		test.check("a session that runs as the agent has all that is in the file",
			shared.hasAll({"note: agent with helper: "}) && !shared.hasAll({"still work"}), shared.said);
		const auto whole = leanft.run({"on"});
		test.check("which is what the other pieces do anyway", !whole.hasAll({"note: "}), whole.said);
		test.makeFolder("one");
		const auto project = leanft.run({"on", "helper", "--project", test.pathOf("one")});
		test.check("a project has to be trusted first",
			project.hasAll({"note: Claude Code runs the hooks of a project's"}), project.said);
	}

	Json ofHelper(Json payload, const std::string& helper) {
		payload["agent_id"] = helper;
		payload["agent_type"] = "lean-ft";
		return payload;
	}

	void holdsOfItsOwn(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("leanft"), "hook"});
		const Json edits = Json::object({{checks.projectFolder() + "/a.php", hookChecks::replacing("a", "b")}});
		const Json edit = checks.projectEdit(edits, "shared", hookChecks::wrote("a.php"));
		checks.says("the check speaks to a helper", CHECK, ofHelper(edit, "first"), "FAILED");
		const Json end = checks.turnEnd("shared");
		for(int time = 0; time < 3; time++) checks.holds("a helper is held", GATE, ofHelper(end, "first"), "FAILED");
		checks.isQuiet("three times", GATE, ofHelper(end, "first"));
		checks.holds("which does not count for another", GATE, ofHelper(end, "second"), "FAILED");
		checks.holds("nor for the session, whose id they share", GATE, end, "FAILED");

		const Json elsewhere = checks.projectEdit(Json::object({{"/etc/hosts", hookChecks::replacing("a", "b")}}),
			"shared", hookChecks::wrote("/etc/hosts"));
		checks.says("an edit elsewhere is not spoken for", CHECK, ofHelper(elsewhere, "third"), "check: skipped");
		checks.isQuiet("and holds the helper that made it as little", GATE, ofHelper(end, "third"));
	}

	void aSessionThatWaits(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("leanft"), "hook"});
		const auto endWith = [&](const std::string& type) {
			Json end = checks.turnEnd("waiting");
			end["background_tasks"] = Json::list({Json::object({{"id", "a1"}, {"type", type}, {"status", "running"}})});
			return end;
		};
		checks.isQuiet("a session is not held while a helper is at work", GATE, endWith("subagent"));
		checks.holds("the helper itself is, though the session's tasks name it", GATE,
			ofHelper(endWith("subagent"), "a1"), "FAILED");
		checks.holds("and so is a session with another task", GATE, endWith("shell"), "FAILED");
	}

	const testGroup GROUP("leanft", {{"the helper's file alone", theFileAlone},
		{"the helper beside the session", besideTheSession}, {"the options of the helper", itsOptions},
		{"what to know of the helper", whatToKnowOfIt}, {"a helper has holds of its own", holdsOfItsOwn},
		{"a session that waits for a helper", aSessionThatWaits}});
}
