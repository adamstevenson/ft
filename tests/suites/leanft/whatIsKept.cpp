// What leanft knows of its own entries after calls for single pieces, and after somebody changed the files by hand.
#include "leanftHome.h"

namespace {
	const std::string ALL_FILE_TOOLS = "Bash,Read,Grep,Glob,Edit,Write,NotebookEdit";

	Json denied(const leanftHome& leanft) {
		const Json settings = leanft.settings();
		return settings["permissions"]["deny"];
	}

	void denyWithAToolLess(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on", "check", "deny", "--model", "sonnet"});
		Json settings = leanft.settings();
		if(denied(leanft).size() != 7) test.stop("not all is denied: " + settings.plain());
		settings["permissions"]["deny"].items().erase(settings["permissions"]["deny"].items().begin());
		leanft.write(settings.plain());
		leanft.run({"off", "check"});
		const Json record = leanft.record();
		test.same("the record stays while entries of leanft's are left", record["deny_added"].size(), 7);
		test.same("without the options, as no piece is on", record["model"], "");
		leanft.run({"off"});
		test.same("so that off takes them out", leanft.settings(), Json::object());
		test.same("and the record with them", leanft.record(), nullptr);
	}

	void anAgentNobodyNames(testCase& test) {
		const leanftHome leanft(test);
		leanft.write(R"({"agent":"mine"})");
		leanft.run({"on", "agent", "check"});
		files::removeFile(leanft.folder() + "/.claude/agents/lean-ft.md");
		leanft.run({"off", "check"});
		leanft.run({"off"});
		test.same("the agent that was there before comes back, though leanft's file was gone", leanft.settings(),
			Json::object({{"agent", "mine"}}));
	}

	void toolsTakenBack(testCase& test) {
		const leanftHome leanft(test);
		for(const std::string piece : {"agent", "allow"}) {
			leanft.run({"on", "--tools", "Bash"});
			const auto on = leanft.run({"on", piece, "--tools", ""});
			test.check("deny follows --tools when only " + piece + " is named", denied(leanft).size() == 7
				&& on.hasAll({", deny\n"}) && !on.hasAll({"agent without deny"}), on.said);
			leanft.run({"off"});
		}
		leanft.write(R"({"permissions":{"deny":["Read","Grep","Glob","Edit","Write","NotebookEdit"]}})");
		const auto on = leanft.run({"on", "allow", "--tools", "Bash"});
		test.check("tools denied by hand do not turn it on", !on.hasAll({"deny: "}) && denied(leanft).size() == 6,
			on.said);
	}

	void nothingToDeny(testCase& test) {
		const leanftHome leanft(test);
		const auto allow = leanft.run({"on", "allow", "--tools", ALL_FILE_TOOLS});
		test.check("deny is not on when nothing is denied",
			allow.hasAll({": on: allow\n"}) && !allow.hasAll({"deny: "}), allow.said);
		test.same("nor in the status", leanft.on(), Json::list({"allow"}));
		const auto deny = leanft.run({"on", "deny"});
		test.check("asked for it says why",
			deny.hasAll({": nothing is turned on\n", "deny: nothing is denied, as --tools"}), deny.said);
		leanft.run({"off", "allow"});
		test.same("nothing is left of it", Json::list({leanft.settings(), leanft.record()}),
			Json::list({Json::object(), nullptr}));

		leanft.run({"on", "deny"});
		leanft.run({"on", "allow", "--tools", ALL_FILE_TOOLS});
		test.check("a deny that was on follows, and lets go of all", denied(leanft).size() == 0, leanft.settingsText());
	}

	void aHelperWithoutARecord(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on", "helper", "--check", "npm test"});
		files::removeFile(leanft.folder() + "/.claude/leanft.json");
		const auto status = leanft.run({"status", "helper"});
		test.check("the status tells of the check its hooks run",
			status.hasAll({"its check: npm test, with your rights"}), status.said);
		leanft.run({"on", "allow", "--model", "opus"});
		test.check("and the next change keeps it", text::contains(leanft.agent(), "autoCheck 'npm test'")
			&& text::contains(leanft.agent(), "doneGate 'npm test'"), leanft.agent());
	}

	void aCheckOfAnotherRecord(testCase& test) {
		const leanftHome leanft(test);
		leanft.run({"on", "check", "--check", "npm test"});
		test.write("home/.claude/leanft.json", R"({"check":"tests.php"})");
		const auto status = leanft.run({"status", "check"});
		test.check("the status goes by the hook and not by the record", status.hasAll({"npm test, with your rights"}),
			status.said);
	}

	void anAgentTakenAway(testCase& test) {
		const leanftHome leanft(test);
		leanft.write(R"({"agent":"mine"})");
		leanft.run({"on", "agent"});
		leanft.run({"on", "agent"});
		leanft.run({"off", "agent"});
		test.same("the agent before the first of two calls comes back", leanft.settings(),
			Json::object({{"agent", "mine"}}));
		leanft.run({"on", "agent"});
		leanft.write("{}");
		leanft.run({"on", "agent"});
		leanft.run({"off", "agent"});
		test.same("one that was taken away since does not", leanft.settings(), Json::object());
	}

	void aFolderThatCannotBeMade(testCase& test) {
		const leanftHome leanft(test);
		const std::string folder = leanft.folder() + "/.claude";
		files::setMode(folder, 0500);
		const auto [exit, said] = leanft.run({"on", "agent"});
		files::setMode(folder, 0700);
		if(files::exists(folder + "/agents")) return;
		test.check("a folder that cannot be made is told with the reason", exit == 1
			&& text::contains(said, "leanft: cannot make " + folder + "/agents: Permission denied"), said);
	}

	const testGroup GROUP("leanft", {{"deny with a tool less", denyWithAToolLess},
		{"an agent nobody names", anAgentNobodyNames}, {"tools taken back", toolsTakenBack},
		{"nothing to deny", nothingToDeny}, {"a helper without a record", aHelperWithoutARecord},
		{"a check of another record", aCheckOfAnotherRecord}, {"an agent taken away", anAgentTakenAway},
		{"a folder that cannot be made", aFolderThatCannotBeMade}});
}
