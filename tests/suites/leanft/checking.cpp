// leanft's two hooks: autoCheck runs a project's check after an edit, and doneGate holds a turn while it fails. The
// check is a PHP file, which runs in a sandbox, or any other file or command.
#include "../hooks/hookChecks.h"
#include "files.h"
#include "regex.h"

namespace {
	const Strings CHECK = {"autoCheck", "tests.php"};
	const Strings GATE = {"doneGate", "tests.php"};
	const std::string FAILING =
		R"(<?php
echo "PASS one\nFAIL two\n    because of three\nPASS four\n1 passed, 1 failed\n";
exit(1);
)";

	hookChecks started(testCase& test) {
		return hookChecks(test, {builtPrograms::path("leanft"), "hook"});
	}

	bool hasPhp() {
		return !process::find("php").empty();
	}

	Json editOf(const hookChecks& checks, const std::string& path, const std::string& session) {
		return checks.projectEdit(Json::object({{path, hookChecks::replacing("a", "b")}}), session, hookChecks::wrote(path));
	}

	// An edit of a file of the project.
	Json ownEdit(const hookChecks& checks) {
		return editOf(checks, checks.projectFolder() + "/a.php", "edits");
	}

	std::string saidOfAnEdit(const hookChecks& checks) {
		return checks.answerTo(CHECK, ownEdit(checks))["hookSpecificOutput"]["additionalContext"].text();
	}

	void whatFailedIsTold(testCase& test) {
		if(!hasPhp()) return;
		const hookChecks checks = started(test);
		const std::string file = checks.projectFolder() + "/a.php";
		checks.isQuiet("a project without a check file is left alone", CHECK, editOf(checks, file, "none"));
		test.write("project/tests.php", FAILING);
		test.same("what failed is told, with its details and the last line",
			regex::replace(R"(~\(\d+\.\d\ds\)~)", "(0s)", saidOfAnEdit(checks)),
			"check: tests.php: exit 1 (0s)\nFAIL two\n    because of three\n1 passed, 1 failed");
		const Json refused = checks.projectEdit(Json::object({{file, hookChecks::replacing("a", "b")}}), "edits",
			R"({"status":"failure","written":[]})");
		checks.isQuiet("nothing after an edit that was refused", CHECK, refused);
		checks.isQuiet("nor after a read", CHECK,
			hookChecks::ftCall("ft_show", Json::object({{"file", "a.php"}}), "edits", "x", checks.projectFolder()));

		test.write("project/tests.php", "<?php\nfor($n = 0; $n < 20; $n++) echo \"FAIL $n\\n\";\necho 'end';\n");
		checks.says("fifteen lines are enough", CHECK, ownEdit(checks), "FAIL 14\n... 5 more failing lines\nend");
		test.write("project/tests.php", "<?php\n");
		const std::string nothing = saidOfAnEdit(checks);
		test.check("a check that prints nothing has its first line alone",
			regex::matches(R"(~^check: tests\.php: exit 0 \(\d+\.\d\ds\)\z~)", nothing), nothing);
	}

	// Claude Code writes a text that was cut inside a character pair with half a pair in it, which is no strict JSON.
	void anEditCutInAPair(testCase& test) {
		const hookChecks checks = started(test);
		const std::string payload = R"({"session_id":"cut","tool_name":"mcp__ftmcp__ft_write","cwd":")"
			+ checks.projectFolder() + R"(","tool_input":{"file":")" + checks.projectFolder()
			+ R"(/a.txt","content":"\ud83d"}})";
		const Json answer = checks.answerToText({"autoCheck", "exit 1"}, payload);
		test.check("the check runs after an edit that holds half a character pair",
			text::contains(answer["hookSpecificOutput"]["additionalContext"].text(), "check: exit 1: exit 1"),
			answer.plain());
	}

	// As when another program has removed it since the edit.
	void aFileThatIsNotThere(testCase& test) {
		const hookChecks checks = started(test);
		test.makeLink(checks.projectFolder(), "link");
		const std::string folder = test.pathOf("link");
		const Json input = Json::object({{"file", folder + "/gone/a.txt"}, {"content", "x"}});
		checks.says("a file that is not there is of the project by its folder, also through a symlink",
			{"autoCheck", "exit 1"}, hookChecks::ftCall("ft_write", input, "gone", "written", folder), "check: exit 1");
	}

	void editsElsewhere(testCase& test) {
		if(!hasPhp()) return;
		const hookChecks checks = started(test);
		const Json end = checks.turnEnd("elsewhere");
		test.write("project/tests.php", FAILING);
		checks.says("an edit elsewhere is not spoken for", CHECK, editOf(checks, "/etc/hosts", "elsewhere"),
			"check: skipped");
		checks.isQuiet("nor does it hold the turn", GATE, end);
		const std::string map = "{\"" + checks.projectFolder()
			+ "/tests.php\": [{\"op\": \"replace\", \"anchor\": \"\ta\", \"with\": \"b\"}]}";
		checks.says("one with a raw tab in its map is", CHECK,
			checks.projectEdit(Json::object({{"files", map}}), "elsewhere", hookChecks::wrote("x")), "FAIL two");
		checks.holds("and from then on the turn is held", GATE, end, "FAIL two");
	}

	void anEditThatCannotBeNoted(testCase& test) {
		if(!hasPhp()) return;
		const hookChecks checks = started(test);
		test.write("project/tests.php", FAILING);
		checks.answerTo(CHECK, editOf(checks, "/etc/hosts", "unnoted"));
		const std::string notes = "temporary/leanft-checks-unnoted.json";
		test.same("an edit elsewhere is noted", test.read(notes), R"({"scope":"outside"})");
		// A folder in its place cannot be replaced by a file.
		files::removeFile(test.pathOf(notes));
		test.makeFolder(notes);
		const Json edit = editOf(checks, checks.projectFolder() + "/a.php", "unnoted");
		const std::string complaint = checks.complaintOn(CHECK, edit);
		test.check("an edit that cannot be noted is said on stderr",
			text::contains(complaint, "autoCheck: the edit cannot be noted"), complaint);
		checks.says("and is checked all the same", CHECK, edit, "FAIL two");
	}

	// The notes lie in a folder that other users may write to.
	void linksInPlaceOfTheNotes(testCase& test) {
		const hookChecks checks = started(test);
		test.write("precious", "precious");
		for(const char* name : {"checks-linked.json", "checks-linked.json.lock", "edits-linked", "gate-linked", "edits-", "gate-",
			"checks-.json"}) {
			test.makeLink(test.pathOf("precious"), std::string("temporary/leanft-") + name);
		}
		for(const std::string session : {"linked", ""}) {
			checks.says("the check runs, session '" + session + "'", {"autoCheck", "exit 1"},
				editOf(checks, checks.projectFolder() + "/a.php", session), "exit 1");
			checks.answerTo({"doneGate", "exit 1"}, checks.turnEnd(session));
		}
		test.same("no note is written through a link", test.read("precious"), "precious");
		checks.isQuiet("no turn is held whose holds cannot be counted for want of a session", {"doneGate", "exit 1"},
			checks.turnEnd(""));
	}

	void replacementsInFiles(testCase& test) {
		const hookChecks checks = started(test);
		const auto replacement = [&](const Json& files, const std::string& answer, const std::string& session) {
			return hookChecks::ftCall("ft_replace", Json::object({{"search", "a"}, {"replacement", "b"}, {"files", files}}),
				session, answer, checks.projectFolder());
		};
		const Strings check = {"autoCheck", "exit 1"};
		const std::string own = checks.projectFolder() + "/a.php";
		const std::string done = "ft: 2 replacement(s) in 1 file(s); done, no need to check\n" + own + ": 2 replacement(s)";
		checks.says("a replacement is checked", check, replacement(Json::list({own}), done, "replaced"), "exit 1: exit 1");
		checks.says("in a single file too", check, replacement(own, done, "replaced"), "exit 1: exit 1");
		checks.says("one elsewhere is not spoken for", check, replacement(Json::list({"/etc/hosts"}), done, "far"), "skipped");
		checks.isQuiet("nor does it hold the turn", {"doneGate", "exit 1"}, checks.turnEnd("far"));
		for(const std::string answer : {"ft: no matches \u2014 nothing written", "ft: no such file: a.php",
			"ft: dry run \u2014 2 replacement(s) in 1 file(s); nothing written"}) {
			checks.isQuiet("nothing was written: " + answer, check, replacement(own, answer, "replaced"));
		}
	}

	void aCheckThatNeverEnds(testCase& test) {
		if(!hasPhp()) return;
		const hookChecks checks = started(test);
		test.write("project/tests.php", "<?php\nwhile(true) echo str_repeat('x', 5000);\n");
		const std::string answer = checks.answerTo(CHECK, ownEdit(checks)).plain();
		// PHP counts the time it computes, so on a busy machine leanft is the first to end it.
		const bool isEnded = text::contains(answer, "Maximum execution time of 10 seconds exceeded")
			|| text::contains(answer, "KILLED after 12 seconds");
		test.check("of a check that never ends little is kept, and why it was ended", answer.size() < 2000 && isEnded,
			text::part(answer, 0, 300));
	}

	void aCheckThatSleeps(testCase& test) {
		if(!hasPhp()) return;
		const hookChecks checks = started(test);
		test.write("project/tests.php", "<?php\nsleep(30);\n");
		checks.says("a check that sleeps is told with the time it had", CHECK, ownEdit(checks),
			"tests.php: KILLED after 12 seconds (12.");
	}

	void whatACheckMayDo(testCase& test) {
		if(!hasPhp()) return;
		const hookChecks checks = started(test);
		test.write("project/tests.php",
			"<?php\n$given = getenv();\nksort($given);\necho json_encode($given, JSON_UNESCAPED_SLASHES);\n");
		const Json variables = Json::object({{"FT_CLI", "1"}, {"HOME", checks.homeFolder()},
			{"PATH", process::environmentValue("PATH")}});
		checks.says("a check is given its three variables whole", CHECK, ownEdit(checks), variables.plain());
		const std::vector<std::pair<std::string, std::string>> refused = {{"shell_exec('id')", "shell_exec"},
			{"file_get_contents('/etc/hostname')", "open_basedir"}, {"fsockopen('127.0.0.1', 1)", "fsockopen"}};
		for(const auto& [code, words] : refused) {
			test.write("project/tests.php", "<?php\n" + code + ";\n");
			checks.says("a check cannot " + code, CHECK, ownEdit(checks), words);
		}
	}

	// What autoCheck says of an edit with this check, its time written as 0.
	std::string saidOf(const hookChecks& checks, const std::string& check) {
		const Json answer = checks.answerTo({"autoCheck", check}, ownEdit(checks));
		return regex::replace(R"(~\(\d+\.\d\ds\)~)", "(0s)", answer["hookSpecificOutput"]["additionalContext"].text());
	}

	void otherChecks(testCase& test) {
		const hookChecks checks = started(test);
		test.write("project/run tests.sh", "#!/bin/sh\npwd\n", 0755);
		test.same("another file of the project is run as it is, in the project", saidOf(checks, "run tests.sh"),
			"check: run tests.sh: exit 0 (0s)\n" + checks.projectFolder());
		test.write("project/plain.sh", "exit 0\n");
		test.same("one that is not executable is told of", saidOf(checks, "plain.sh"),
			"check: plain.sh was not run: plain.sh is not executable");
		checks.isQuiet("and holds no turn", {"doneGate", "plain.sh"}, checks.turnEnd("plain"));

		testEnvironment::set("SECRET_OF_THE_USER", "seen");
		test.same("a command line goes to the shell, with the user's environment",
			saidOf(checks, "echo one && echo $SECRET_OF_THE_USER"),
			"check: echo one && echo $SECRET_OF_THE_USER: exit 0 (0s)\nseen");
		test.same("a program on PATH is a command too", saidOf(checks, "true"), "check: true: exit 0 (0s)");
		test.check("one that is missing fails in the shell's words",
			text::contains(saidOf(checks, "no-such-program now"), "exit 127 (0s)\n"), saidOf(checks, "no-such-program now"));
	}

	void whatACommandFailedOn(testCase& test) {
		const hookChecks checks = started(test);
		std::string output = "compiling\n";
		for(int number = 0; number < 40; number++) output += "ok " + std::to_string(number) + "\n";
		output += "not ok 41 - adds up\n  expected 3\n  got 4\nok 42\n" + text::repeat("ok more\n", 20) + "1 of 62 failed\n";
		test.write("project/output.txt", output);
		const std::string said = saidOf(checks, "cat output.txt >&2; exit 3");
		test.same("the line that failed with its details, and the last ten", said,
			"check: cat output.txt >&2; exit 3: exit 3 (0s)\nnot ok 41 - adds up\n  expected 3\n  got 4\n"
				+ text::repeat("ok more\n", 9) + "1 of 62 failed");
		checks.holds("such a check holds the turn", {"doneGate", "cat output.txt; exit 3"}, checks.turnEnd("command"),
			"not ok 41 - adds up");
		checks.isQuiet("and one that passes does not", {"doneGate", "cat output.txt"}, checks.turnEnd("command"));

		const std::string endless = saidOf(checks, "yes error | head -c 5000000; exit 1");
		test.check("output without end is cut in the middle", endless.size() < 2000
			&& text::contains(endless, "more failing lines"), text::part(endless, 0, 300));
		const std::string wide = saidOf(checks, "head -c 5000 /dev/zero | tr '\\0' x; exit 1");
		test.check("and so is a long line", wide.size() < 700 && text::endsWith(wide, "xxx..."), wide);
	}

	void filesThatAreNoCheck(testCase& test) {
		const hookChecks checks = started(test);
		test.write("outside.php", "<?php\n");
		test.makeLink(test.pathOf("outside.php"), "project/linked.php");
		for(const std::string file : {"../outside.php", "linked.php", "missing.php", "/etc/passwd"}) {
			checks.isQuiet(file + " is no check file of the project", {"autoCheck", file}, ownEdit(checks));
		}
	}

	void theEndOfATurn(testCase& test) {
		if(!hasPhp()) return;
		const hookChecks checks = started(test);
		Json end = checks.turnEnd("gate");
		end["hook_event_name"] = "Stop";
		test.write("project/tests.php", FAILING);
		for(const std::string time : {"first", "second", "third"}) {
			checks.holds("tests that fail hold the turn a " + time + " time", GATE, end,
				"The tests do not pass:\ntests.php: exit 1");
		}
		checks.isQuiet("and then let it end", GATE, end);
		const hookChecks::variables noTemporary = {{"TMPDIR", test.pathOf("project/tests.php")}};
		checks.isQuiet("holds that cannot be counted would never end, so there are none", GATE, end, noTemporary);
		const std::string complaint = checks.complaintOn(GATE, end, noTemporary);
		test.check("and stderr says why", text::contains(complaint, "its holds cannot be counted"), complaint);
		test.same("the holds are counted by session", test.read("temporary/leanft-checks-gate.json"), R"({"holds":3})");
		test.write("project/tests.php", "<?php\necho \"PASS\\n\";\n");
		checks.isQuiet("tests that pass let it end", GATE, end);
		test.same("and clear the count", test.read("temporary/leanft-checks-gate.json"), R"({"holds":0})");
	}

	const testGroup GROUP("leanft", {{"what failed is told", whatFailedIsTold},
		{"an edit cut in a pair", anEditCutInAPair}, {"a file that is not there", aFileThatIsNotThere},
		{"edits elsewhere", editsElsewhere},
		{"an edit that cannot be noted", anEditThatCannotBeNoted}, {"links in place of the notes", linksInPlaceOfTheNotes},
		{"replacements in files", replacementsInFiles}, {"a check that never ends", aCheckThatNeverEnds},
		{"a check that sleeps", aCheckThatSleeps}, {"what a check may do", whatACheckMayDo},
		{"other checks", otherChecks}, {"what a command failed on", whatACommandFailedOn},
		{"files that are no check", filesThatAreNoCheck}, {"the end of a turn", theEndOfATurn}});
}
