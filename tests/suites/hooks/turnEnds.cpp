// ft-hook's cleanCodeGate: what holds a turn, with a review and without one.
#include "files.h"
#include "hookChecks.h"

#include <unistd.h>

namespace {
	const Strings LINT = {"cleanCodeLint"};
	const Strings GATE = {"cleanCodeGate"};
	const std::string SKIP_LOG = "home/.claude/clean-code-gate-skips.log";

	hookChecks started(testCase& test) {
		return hookChecks(test, {builtPrograms::path("ft-hook")});
	}

	// Twelve lines indented with spaces, over the size of an edit that is let go.
	std::string spacedLines() {
		return text::repeat("    $x = 1;\n", 12);
	}

	// Hands the linter an edit that put the text into the file, which is written too.
	void edit(testCase& test, const hookChecks& checks, const std::string& name, const std::string& content,
		const std::string& session) {
		test.write(name, content);
		const Json input = Json::object({{test.pathOf(name), hookChecks::replacing("x", content)}});
		checks.answerTo(LINT, checks.projectEdit(input, session));
	}

	void turnsThatEnd(testCase& test) {
		const hookChecks checks = started(test);
		checks.isQuiet("a turn that touched nothing ends", GATE, checks.turnEnd("idle"));
		const std::string file = checks.projectFolder() + "/a.php";
		const Json small = hookChecks::replacing("x", "    $x = 1;\n\t$y = 2;");
		checks.says("the linter names the one edit that is not held", LINT,
			checks.projectEdit(Json::object({{file, small}}), "tiny"), "except after a small edit of one file");
		checks.isQuiet("and a turn with such an edit ends", GATE, checks.turnEnd("tiny"));
		edit(test, checks, "outside.php", spacedLines(), "outside");
		checks.isQuiet("a file elsewhere is not gated", GATE, checks.turnEnd("outside"));
		edit(test, checks, "project/a.php", spacedLines(), "testing");
		test.write("temporary/leanft-checks-testing.json", R"({"holds":1})");
		checks.isQuiet("nor any while the tests fail", GATE, checks.turnEnd("testing"));
	}

	void findingsThatHold(testCase& test) {
		const hookChecks checks = started(test);
		edit(test, checks, "project/a.php", spacedLines(), "bad");
		for(const std::string time : {"first", "second", "third"}) {
			checks.holds("a finding holds the turn a " + time + " time", GATE, checks.turnEnd("bad"), "house style is tabs");
		}
		test.check("without asking a model", checks.prompt().empty(), checks.prompt());
		checks.isQuiet("and then it gives up", GATE, checks.turnEnd("bad"));
		test.check("which it logs",
			text::contains(test.read(SKIP_LOG), "gave up after 3 holds  " + checks.projectFolder() + "/a.php"),
			test.read(SKIP_LOG));
	}

	void aFindingThatStands(testCase& test) {
		const hookChecks checks = started(test);
		const std::string bad = "    $bad = 1;";
		const std::string file = checks.projectFolder() + "/standing.php";
		const std::string clean = "\t$y = 1;\n" + text::repeat("\t$z = 1;\n", 12);
		test.write("project/standing.php", bad + "\n\t$y = 1;\n");
		for(const Json& ops : {hookChecks::replacing("x", bad), hookChecks::replacing("\t$y = 0;", clean)}) {
			checks.answerTo(LINT, checks.projectEdit(Json::object({{file, ops}}), "standing"));
		}
		checks.holds("a clean edit elsewhere leaves a finding standing", GATE, checks.turnEnd("standing"),
			"standing.php: indented with spaces");
	}

	void holdsThatCannotBeCounted(testCase& test) {
		const hookChecks checks = started(test);
		edit(test, checks, "project/uncounted.php", spacedLines(), "uncounted");
		test.makeFolder("home/.claude/clean-code-state", 0500);
		const Json answer = checks.answerTo(GATE, checks.turnEnd("uncounted"));
		test.check("holds that cannot be counted would never end, so there are none", answer.isNull() || ::geteuid() == 0,
			answer.plain());
		test.makeFolder("home/.claude/clean-code-state", 0700);
		checks.holds("once they can be, the turn is held", GATE, checks.turnEnd("uncounted"), "house style is tabs");
	}

	// A folder where a file is to be written cannot be replaced by it, by root neither.
	void recordsThatCannotBeWritten(testCase& test) {
		const hookChecks checks = started(test);
		test.makeFolder("home/.claude/clean-code-state/unnoted.json");
		const Json input = Json::object({{checks.projectFolder() + "/a.php", hookChecks::replacing("x", spacedLines())}});
		const Json unnoted = checks.projectEdit(input, "unnoted");
		const std::string complaint = checks.complaintOn(LINT, unnoted);
		test.check("an edit the gate will not know of is told on stderr",
			text::contains(complaint, "the edit cannot be noted, so cleanCodeGate does not know of it"), complaint);
		checks.says("and linted all the same", LINT, unnoted, "MUST FIX");

		edit(test, checks, "project/logged.php", spacedLines(), "logged");
		test.makeFolder(SKIP_LOG);
		for(int hold = 0; hold < 3; hold++) checks.answerTo(GATE, checks.turnEnd("logged"));
		const std::string unlogged = checks.complaintOn(GATE, checks.turnEnd("logged"));
		test.check("a line the log cannot take goes to stderr",
			text::contains(unlogged, "cannot write " + test.pathOf(SKIP_LOG))
				&& text::contains(unlogged, "gave up after 3 holds"), unlogged);

		test.makeFolder("temporary/cleancode-nudge-nudged.json");
		const std::string nudged = checks.complaintOn({"cleanCodeNudge"}, checks.projectEdit(input, "nudged"));
		test.check("so does it when a nudge cannot be noted", text::contains(nudged, "what it said cannot be noted"), nudged);
	}

	// Claude Code runs the hooks of parallel calls side by side.
	void editsSideBySide(testCase& test) {
		const hookChecks checks = started(test);
		constexpr long long EDITS = 40;
		for(long long number = 0; number < EDITS; number++) {
			const std::string name = std::to_string(number);
			const Json input = Json::object({{checks.projectFolder() + "/" + name + ".php", hookChecks::replacing("x", "$a;")}});
			test.write("calls/" + name, checks.projectEdit(input, "race").plain());
		}
		const std::string program = text::shellQuoted(builtPrograms::path("ft-hook"));
		programAnswer::ofShell("for call in " + text::shellQuoted(test.pathOf("calls")) + "/*; do " + program
			+ " cleanCodeLint < \"$call\" & done; wait");
		test.same("edits side by side are all remembered", checks.lintState("race")["touched"].size(), EDITS);
		const std::string states = checks.homeFolder() + "/.claude/clean-code-state";
		test.same("and nothing else stays beside the state", files::matching(states + "/*"),
			Json::list({states + "/race.json"}));
	}

	void tagsAndBraces(testCase& test) {
		const hookChecks checks = started(test);
		const std::string openPage = "<?php\n" + text::repeat("$a = 1;\n", 12) + "?>\n";
		edit(test, checks, "project/page.php", openPage, "page");
		checks.holds("a tag at the end of a file holds the turn", GATE, checks.turnEnd("page"), "trailing ?>");
		test.write("project/page.php", openPage + "<h1>Title</h1>\n");
		const bool isRemembered = !checks.lintState("page").isNull();
		const Json answer = checks.answerTo(GATE, checks.turnEnd("page"), {{"PATH", test.pathOf("none")}});
		test.check("until a page follows it", isRemembered && !text::contains(answer.plain(), "trailing"), answer.plain());
		edit(test, checks, "project/allman.php", "<?php\nif($a)\n{\n" + text::repeat("\t$a = 1;\n", 12) + "}\n", "allman");
		checks.holds("and so does a brace below its if", GATE, checks.turnEnd("allman"), "opening brace on its own line");
	}

	void reviewsOfATurn(testCase& test) {
		const hookChecks checks = started(test);
		const std::string lines = text::repeat("int y;\n", 20);
		const std::string file = checks.projectFolder() + "/whole.cpp";
		test.write("project/whole.cpp", "int x;\n" + lines);
		const Json written = checks.projectEdit(Json::object({{file, hookChecks::replacing("x", lines)}}), "review");
		const Json finding = Json::object({{"path", file}, {"line", 2}, {"problem", "y is declared twice"}});

		checks.answerTo(LINT, written);
		checks.reviewerSays(hookChecks::verdict("BLOCK", Json::list({finding})));
		checks.holds("a review that blocks holds the turn", GATE, checks.turnEnd("review"),
			"whole.cpp:2: y is declared twice");
		test.same("a small C++ file is reviewed whole", checks.reviewed().keys(), Json::list({file + " (the whole file)"}));
		checks.reviewerSays(hookChecks::verdict("PASS"));
		checks.isQuiet("a review that passes lets it end", GATE, checks.turnEnd("review"));
		test.same("and the next turn starts from nothing", checks.lintState("review"), nullptr);
		checks.answerTo(LINT, written);
		checks.reviewerSays("");
		checks.isQuiet("one that could not run lets it end too", GATE, checks.turnEnd("review"));
		test.check("and is logged", text::contains(test.read(SKIP_LOG), "unreviewed  "), test.read(SKIP_LOG));
	}

	// "int lineN = N;" for each line of a file that is too long to be reviewed whole.
	Strings longFile() {
		Strings lines;
		for(int number = 1; number <= 2000; number++) {
			lines.push_back("int line" + std::to_string(number) + " = " + std::to_string(number) + ";");
		}
		return lines;
	}

	// The lines from first to last as the reviewer is shown them.
	std::string numbered(const Strings& lines, std::size_t first, std::size_t last) {
		std::string shown;
		for(std::size_t number = first; number <= last; number++) {
			shown += std::to_string(number) + ":" + lines[number - 1] + "\n";
		}
		return shown;
	}

	void reviewOfALongFile(testCase& test) {
		const hookChecks checks = started(test);
		const std::string file = checks.projectFolder() + "/long.cpp";
		const std::string block = "int added = 1;\n" + text::repeat("return;\n", 12) + "int last = 2;";
		Strings lines = longFile();
		lines[999] = "int line1000 = changed(1000);";
		lines.push_back(block);
		lines = text::split("\n", text::join("\n", lines));
		test.write("project/long.cpp", text::join("\n", lines) + "\n");
		Json ops = hookChecks::replacing("1000;", "changed(1000)");
		ops.push(hookChecks::replacing("x", block).items()[0]);
		checks.answerTo(LINT, checks.projectEdit(Json::object({{file, ops}}), "long"));
		checks.reviewerSays(hookChecks::verdict("PASS"));
		checks.isQuiet("a turn that edited a long file is reviewed", GATE, checks.turnEnd("long"));
		test.same("the reviewer sees the lines around each edit as they stand, and no piece of a line",
			checks.reviewed()[file + " (parts of the file)"],
			"...\n" + numbered(lines, 985, 1015) + "...\n" + text::trimRight(numbered(lines, 1986, 2014)));
	}

	void editNobodyFinds(testCase& test) {
		const hookChecks checks = started(test);
		const std::string file = checks.projectFolder() + "/long.cpp";
		test.write("project/long.cpp", text::join("\n", longFile()));
		const std::string everywhere = text::repeat("int line\n", 12);
		const Json input = Json::object({{file, hookChecks::replacing("x", everywhere)}});
		checks.answerTo(LINT, checks.projectEdit(input, "lost"));
		checks.reviewerSays(hookChecks::verdict("PASS"));
		checks.isQuiet("an edit whose place cannot be told holds nothing", GATE, checks.turnEnd("lost"));
		test.check("and is logged as not reviewed", text::contains(test.read(SKIP_LOG), "unreviewed  " + file),
			test.read(SKIP_LOG));
	}

	const testGroup GROUP("hooks", {{"turns that end", turnsThatEnd}, {"findings that hold a turn", findingsThatHold},
		{"a finding that stands", aFindingThatStands}, {"holds that cannot be counted", holdsThatCannotBeCounted},
		{"records that cannot be written", recordsThatCannotBeWritten}, {"edits side by side", editsSideBySide},
		{"tags and braces", tagsAndBraces}, {"reviews of a turn", reviewsOfATurn},
		{"the review of a long file", reviewOfALongFile}, {"an edit nobody finds", editNobodyFinds}});
}
