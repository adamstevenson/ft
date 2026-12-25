// What codeloop does between the turns: it goes on while the tests fail, and stops when they pass, at the budget, at
// the last turn, or when claude cannot go on.
#include "encoding.h"
#include "loopHome.h"

namespace {
	// A project whose tests pass once the file "state" says so.
	void addTests(testCase& test) {
		test.write("project/check.sh", "#!/bin/sh\n. ./state\n", 0755);
		test.write("project/state", "echo 'FAILED: nothing is written yet'; exit 1\n");
	}

	Json writing(const std::string& state, const std::string& says) {
		return Json::object({{"writes", Json::object({{"state", state}})}, {"says", says}});
	}

	void refusedCalls(testCase& test) {
		const loopHome home(test);
		const Json refused = Json::list({"ft_write", Json::object({{"file", "state"}, {"content", "again"}})});
		const Json unknown = Json::list({"ft_show", Json::object({{"file", "nowhere"}})});
		home.plays({Json::object({{"writes", Json::object({{"state", "first"}})},
			{"calls", Json::list({refused, unknown})}})});
		const programAnswer run = home.run({"--no-sandbox"});
		test.check("a refused edit is a call and no edit", run.says(": 3 tool calls, 1 edit, "), run.output);
	}

	void testsThatFailTwice(testCase& test) {
		const loopHome home(test);
		addTests(test);
		home.plays({writing("echo 'FAILED one'; exit 1\n", "first"), writing("echo 'FAILED two'; exit 1\n", "second"),
			writing("echo fine\n", "third")});
		const programAnswer run = home.run({"--no-sandbox", "--check", "check.sh"}, "make it work");
		const Strings messages = home.messages();
		if(messages.size() != 3) test.stop("not three turns: " + run.all());
		test.same("the first turn is the task", messages[0], "make it work");
		test.check("the second begins with what failed",
			text::startsWith(messages[1], "The tests do not pass:\ncheck.sh: exit 1")
			&& text::contains(messages[1], "FAILED one"), messages[1]);
		test.check("and so does the third", text::contains(messages[2], "FAILED two"), messages[2]);
		test.same("the tests pass, so it is done", run.exit, 0);
		const std::string last = loopHome::lastLine(run);
		test.check("the last line says so, with the turns and the whole cost",
			text::startsWith(last, "codeloop: done, and the tests pass; 3 turns, $1.50; transcript: /"), last);
		test.check("each answer is shown", run.says("first\n") && run.says("second\n") && run.says("third\n"),
			run.output);
		test.check("and each turn has its own cost",
			text::countOf(run.output, ": 1 tool call, 1 edit, $0.50\n") == 3, run.output);

		const Strings hookWords = home.hookWords();
		test.check("the tests run after each edit as well", hookWords.size() == 3
			&& text::contains(hookWords[0], "check: check.sh: exit 1") && text::contains(hookWords[0], "FAILED one")
			&& text::contains(hookWords[2], "check: check.sh: exit 0"), text::join("\n", hookWords));
		test.same("the transcript has what was done between the turns",
			text::join(" ", loopHome::eventsIn(home.transcriptOf(run))), "start send tests send tests send tests end");
		home.leavesNoFile("and no temporary file is left");
	}

	void aProjectWithoutTests(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object({{"says", "done"}})});
		const programAnswer run = home.run({"--no-sandbox"});
		test.answers("there is nothing to hold it to", run, 0, "codeloop: done; the project has no tests.php");
		test.same("one turn", home.messages().size(), 1);
	}

	void testsTakenAway(testCase& test) {
		const loopHome home(test);
		addTests(test);
		const Json removing = Json::list({"ft_rm", Json::object({{"file", "check.sh"}})});
		home.plays({Json::object({{"calls", Json::list({removing})}})});
		const programAnswer run = home.run({"--no-sandbox", "--check", "check.sh", "--turns", "1"});
		test.answers("tests that are gone do not pass", run, 1, "check.sh is not there any more");
	}

	void turnsUsedUp(testCase& test) {
		const loopHome home(test);
		addTests(test);
		const Json idle = Json::object({{"says", "I am done"}, {"cost", 0.25}});
		home.plays({idle, idle, idle, idle, idle});
		programAnswer run = home.run({"--no-sandbox", "--check", "check.sh"});
		test.answers("after four turns it gives up", run, 1,
			"codeloop: not done: the tests still fail, and no turn is left; 4 turns, $1.00;");
		test.same("and not later", home.messages().size(), 4);
		test.write("log/messages", "");
		run = home.run({"--no-sandbox", "--check=check.sh", "--turns=2"});
		test.same("--turns says after how many", home.messages().size(), 2);
		test.same("which is no success", run.exit, 1);
	}

	void budgetReached(testCase& test) {
		const loopHome home(test);
		addTests(test);
		const Json idle = Json::object({{"says", "I am done"}});
		home.plays({idle, idle, idle, idle});
		programAnswer run = home.run({"--no-sandbox", "--check", "check.sh", "--budget", "0.75"});
		test.answers("no turn follows once the budget is spent", run, 1,
			"not done: the tests fail, and the budget of $0.75 is used up; 2 turns, $1.00;");
		test.same("claude knows it too, for the time within a turn", home.optionGiven("--max-budget-usd"), "0.75");

		const Json stopped = Json::object({{"subtype", "error_max_budget_usd"}, {"is_error", true}, {"result", ""}});
		home.plays({Json::object({{"cost", 0.8}, {"result", stopped}})});
		run = home.run({"--no-sandbox", "--check", "true", "--budget", "0.75"});
		test.answers("claude's own stop is told as that, whatever the tests say", run, 1,
			"not done: the budget of $0.75 is used up; 1 turn, $0.80;");

		home.plays({Json::object({{"cost", 3}})});
		run = home.run({"--no-sandbox", "--check", "true"});
		test.answers("what is finished stays so, though it cost more", run, 0,
			"done, and the tests pass; 1 turn, $3.00;");
	}

	void claudeThatEnds(testCase& test) {
		const loopHome home(test);
		addTests(test);
		home.plays({Json::object({{"says", "first"}}), Json::object({{"exits", 3}})});
		const programAnswer run = home.run({"--no-sandbox", "--check", "check.sh"});
		test.answers("it is told with the exit code and claude's last words", run, 1,
			"codeloop: not done: Claude Code ended before it was done, with exit code 3: something broke; 2 turns, "
			"$0.50 without the last turn;");
		home.leavesNoFile("and no temporary file is left");
	}

	void garbage(testCase& test) {
		const loopHome home(test);
		const Json lines = Json::list({"no JSON", "", "{\"type\":", "[1, 2]", "{\"kind\": \"other\"}", "\"\\ud800\""});
		home.plays({Json::object({{"raw", lines}, {"says", "still here"}})});
		const programAnswer run = home.run({"--no-sandbox"});
		test.answers("lines that are no events are passed over", run, 0, "still here");
		const std::vector<Json> entries = home.transcriptOf(run);
		const bool areAllJson = std::ranges::all_of(entries, [](const Json& entry) { return entry.isObject(); });
		const Strings events = loopHome::eventsIn(entries);
		test.check("the transcript is JSON all the same", areAllJson && entries.size() > 5);
		test.same("and holds them as what they are", std::ranges::count(events, "no event"), 4);
	}

	void errorsOfClaude(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object({{"result", Json::object({{"is_error", true}, {"result", "Invalid API key"}})}})});
		test.answers("an error in place of an answer is no success", home.run({"--no-sandbox"}), 1,
			"not done: Claude Code reports an error: Invalid API key;");
		home.plays({Json::object({{"result", Json::object({{"subtype", "error_during_execution"}, {"result", nullptr},
			{"errors", Json::list({"it broke", "badly"})}})}})});
		test.answers("nor is one that comes with a list", home.run({"--no-sandbox"}), 1, "error: it broke; badly;");
		home.plays({Json::object({{"server", "failed"}})});
		test.answers("a session without the tools is ended at once", home.run({"--no-sandbox"}), 1,
			"not done: ft-mcp did not start, so there are no tools; 1 turn, $0.00 without the last turn;");
	}

	// Claude Code writes a text that was cut inside a character pair with half a pair in it, which is no strict JSON.
	void anAnswerCutInAPair(testCase& test) {
		const loopHome home(test);
		const std::string line = R"({"type":"result","subtype":"success","result":"cut \ud83d","total_cost_usd":0.1})";
		home.plays({Json::object({{"raw", Json::list({line})}, {"says", "not awaited"}})});
		const programAnswer run = home.run({"--no-sandbox"});
		test.check("an answer that was cut inside a character pair ends the turn like any other",
			run.exit == 0 && run.says("\ncut \uFFFD\n") && run.says("; 1 turn, $0.10;"), run.all());
	}

	void aCostThatFalls(testCase& test) {
		const loopHome home(test);
		addTests(test);
		home.plays({Json::object({{"cost", 0.5}}), Json::object({{"cost", -0.75}})});
		const programAnswer run = home.run({"--no-sandbox", "--check", "check.sh", "--turns", "2"});
		test.answers("a cost below the one before is none", run, 1, "; 2 turns, $0.50 without the last turn;");
		test.check("and no turn earns money", !run.says("$-"), run.output);
	}

	void aLongError(testCase& test) {
		const loopHome home(test);
		const std::string words = "x" + text::repeat("\u00e9", 300);
		home.plays({Json::object({{"result", Json::object({{"is_error", true}, {"result", words}})}})});
		const std::string last = loopHome::lastLine(home.run({"--no-sandbox"}));
		test.check("a long error is cut between two characters",
			encoding::isUtf8(last) && text::contains(last, "\u00e9…; 1 turn"), last);
	}

	void aLongLineOfTheTests(testCase& test) {
		const loopHome home(test);
		test.write("project/output.txt", "x" + text::repeat("\u00e9", 300) + "\n");
		home.plays({Json::object(), Json::object()});
		home.run({"--no-sandbox", "--check", "cat output.txt; exit 1", "--turns", "2"});
		const std::string told = home.messages().back();
		test.check("a long line of the tests is cut between two characters",
			text::contains(told, "\u00e9...") && !text::contains(told, "\uFFFD"), told);
	}

	const testGroup GROUP("codeloop", {{"refused calls", refusedCalls}, {"tests that fail twice", testsThatFailTwice},
		{"an answer cut in a pair", anAnswerCutInAPair}, {"a cost that falls", aCostThatFalls},
		{"a long error", aLongError}, {"a long line of the tests", aLongLineOfTheTests},
		{"a project without tests", aProjectWithoutTests}, {"tests taken away", testsTakenAway},
		{"turns used up", turnsUsedUp}, {"budget reached", budgetReached}, {"claude that ends", claudeThatEnds},
		{"garbage", garbage}, {"errors of claude", errorsOfClaude}});
}
