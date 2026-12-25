// ft-hook's cleanCodeLint: the house style it finds broken in what an edit wrote, and the edits it reads.
#include "files.h"
#include "hookChecks.h"

namespace {
	const Strings LINT = {"cleanCodeLint"};

	hookChecks started(testCase& test) {
		return hookChecks(test, {builtPrograms::path("ft-hook")});
	}

	// Writes texts, each in a session of its own.
	class styleReader {
	public:
		explicit styleReader(const hookChecks& checks) : checks(checks) {}

		// The rules the text breaks when it is written into a file: "hard tabs, soft ternary".
		std::string rulesIn(const std::string& path, const std::string& written) {
			const std::string session = "rules-" + std::to_string(++sessions);
			checks.answerTo(LINT, hookChecks::ftCall("ft_write", Json::object({{"file", path}, {"content", written}}), session));
			const Json state = checks.lintState(session);
			Strings rules;
			for(const Json& found : state["violations"][path].items()) {
				rules.push_back(found["severity"].text() + " " + found["rule"].text());
			}
			return text::join(", ", rules);
		}

	private:
		const hookChecks& checks;
		int sessions = 0;
	};

	struct styleCase {
		std::string path;
		std::string written;
		std::string rules;
	};

	void checkRules(testCase& test, const std::vector<styleCase>& cases) {
		const hookChecks checks = started(test);
		styleReader reader(checks);
		for(const auto& [path, written, rules] : cases) {
			test.same(path + " " + Json(written).encoded({}).value_or(""), reader.rulesIn(path, written), rules);
		}
	}

	void rulesOfTheHouse(testCase& test) {
		checkRules(test, {
			{"/a.php", "    $x = 1;", "hard tabs"},
			{"/a.php", "\t$x = 1;", ""},
			{"/a.php", "\tif($x)\n\t{\n\t\treturn;\n\t}", "hard brace"},
			{"/a.php", "\tif($x && $y) {\n\t\treturn;\n\t}", ""},
			{"/a.cpp", "\t{\n\t\tguard held;\n\t}", "soft brace"},
			{"/a.php", "$x = 1;\n?>", "hard close-tag"},
			{"/a.js", "let x = 1;\n?>", ""},
			{"/a.php", "\tif(!$row){ return null; }", "hard one-line-if"},
			{"/a.php", "\tif(!$row) return null;", ""},
			{"/a.cpp", "\tif(!row) { return 0; }", "hard one-line-if"},
			{"/a.php", "\tif($x){ a(); } else { b(); }", ""},
			{"/a.php", "\tif($x){ a(); b(); }", ""},
			{"/a.php", "\t$x = $y > 1 ? $a : $b;", "hard ternary"},
			{"/a.hpp", "\tint x = y > 1 ? a : b;", "hard ternary"},
			{"/a.php", "\t$x = $y ?? $z;", ""},
			{"/a.php", "\t$x = $y?->z();", ""},
			{"/a.js", "\tlet x = y?.z;", ""},
			{"/a.php", "\t$x = $y ? 'a' : 'b';", "soft ternary"},
			{"/a.scss", "\ta:hover { color: red; }", ""},
			{"/a.php", "\tfunction do_thing() {", "soft name-case"},
			{"/a.php", "class FooBar {", "soft name-case"},
			{"/a.php", "\tfunction doThing() {", ""},
			{"/a.php", "\tfunction __construct() {", ""},
			{"/a.php", "\tvar_dump($x);", "soft leftover"},
			{"/a.php", "\tif($x === true) return;", "soft redundant"},
			{"/a.php", "\t$x = 1;\r\n    $y = 2;\r\n", "hard tabs"},
			{"/a.md", "    text", ""},
		});
	}

	// Comments, texts and pages hold what would break a rule in code.
	void textThatIsNoCode(testCase& test) {
		checkRules(test, {
			{"/a.php", "\t// use $a > 1 ? x : y here", ""},
			{"/a.php", "\t// var_dump($x);", ""},
			{"/a.php", "/**\n * Reads one row.\n */\nfunction row() {", ""},
			{"/a.js", "/**\n * @param {string} name\n */", ""},
			{"/a.css", "/*\n   Buttons\n*/", ""},
			{"/a.php", "/* one */\n    $x = 1;", "hard tabs"},
			{"/a.php", "$sql = \"SELECT a\n    FROM b\";\n$x = 1;", ""},
			{"/a.php", "$x = 'it';\n    $y = 1;", "hard tabs"},
			{"/a.php", "$t = <<<EOT\n<ul>\n  <li>{\n{\n?>\n  EOT;\n    $y = 1;", "hard tabs"},
			{"/a.php", "<p>Don't</p>\n<?php\n    $y = 'a';", "hard tabs"},
			{"/a.js", "let t = `\n  <li>`;\n    f();", "hard tabs"},
			{"/a.cpp", "auto t = R\"x(\n    text )\"\n)x\";\n    f();", "hard tabs"},
			{"/a.php", "<?php\n$title = 1;\n?>\n<h1>Title</h1>", ""},
			{"/a.php", "$x = 1;\n?>\n\n", "hard close-tag"},
			{"/a.js", "\tf();\n\t{\n\t\tlet x = 1;\n\t}", "soft brace"},
			{"/a.js", "\tconst list = [\n\t{\n\t\ta: 1,\n\t},\n\t];", "soft brace"},
			{"/a.js", "\ttry\n\t{", "hard brace"},
			{"/a.scss", "\t@if ($dark) { color: white; }", ""},
			{"/a.js", "\t// if(x) { stop(); }", ""},
			{"/a.php", "\t * if($x) { stop(); }", ""},
			{"/a.js", "\tgo(); // if(x) { stop(); }", ""},
			{"/a.php", "\tgo(); # $a > 1 ? x : y", ""},
			{"/a.js", "\tif(x) { go(); } // why", "hard one-line-if"},
			{"/a.js", "\tlet u = 'a//b' + (y > 1 ? c : d);", "soft ternary"},
			{"/a.js", "\tlet p = /\\\"/;\n    f();\n\tlet q = /\\\"/;", "hard tabs"},
			{"/a.js", "\tlet t = `never closed\n    f();", ""},
			{"/a.php", "$t = <<<EOT\n    never closed", ""},
			{"/a.php", "\t$x = 1; //" + text::repeat("x", 1980), ""},
			{"/a.php", "    $x = 1; //" + text::repeat("x", 1980), "hard tabs"},
			{"/a.php", "    $x = 1; //" + text::repeat("x", 2000), ""},
		});
	}

	// ft's own, found from the folder this program was built into.
	Strings sourcesOfTheHooks() {
		std::string folder = files::folderOf(process::ownPath());
		while(folder != "/" && !files::isFolder(folder + "/src/hooks")) folder = files::folderOf(folder);
		Strings sources = files::matching(folder + "/src/hooks/*");
		const Strings others = files::matching(folder + "/src/leanft/*");
		sources.insert(sources.end(), others.begin(), others.end());
		return sources;
	}

	void styleOfTheHooks(testCase& test) {
		const hookChecks checks = started(test);
		styleReader reader(checks);
		const Strings sources = sourcesOfTheHooks();
		if(sources.empty()) test.stop("cannot find src/hooks above " + process::ownPath());
		for(const std::string& path : sources) {
			const std::string found = reader.rulesIn(path, test.read(path));
			test.check("the hooks keep to the style they hold others to: " + files::nameOf(path),
				!text::contains(found, "hard"), found);
		}
	}

	void textInAFile(testCase& test) {
		const hookChecks checks = started(test);
		styleReader reader(checks);
		const auto rulesOnDisk = [&](const std::string& content, const std::string& written) {
			test.write("project/ondisk.php", content);
			return reader.rulesIn(checks.projectFolder() + "/ondisk.php", written);
		};
		test.same("text put into the middle of a line is not indented",
			rulesOnDisk("<?php\n\tif($b) $a = 2;\n", " $a = 2;"), "");
		test.same("nor does it leave a tag at the end", rulesOnDisk("<?php\necho 1; ?>\n", "?>"), "");
		test.same("what is wrong with it is said and holds nothing",
			rulesOnDisk("<?php\n\t$a = $b > 1 ? c : d;\n", "$b > 1 ? c : d"), "soft ternary");
		test.same("a whole line is judged as before", rulesOnDisk("<?php\r\n    $a = 2;\r\n", "    $a = 2;"), "hard tabs");
		test.same("an older line is not", rulesOnDisk("<?php\n    $old = 1;\n\t$a = 2;\n", "\t$a = 2;"), "");
		test.same("one inside a text of the file is content",
			rulesOnDisk("<?php\n$sql = '\n    FROM b\n';\n", "    FROM b"), "");
		test.same("a tag is at the end when the file ends there",
			rulesOnDisk("<?php\n$a = 1;\n?>\n", "?>"), "hard close-tag");
		test.same("and not when a page follows", rulesOnDisk("<?php\n$a = 1;\n?>\n<p>\n", "?>"), "");
	}

	// Texts nobody closed and lines without end, each of which took minutes.
	void longInput(testCase& test) {
		const hookChecks checks = started(test);
		const std::vector<std::pair<std::string, std::string>> texts = {{"/a.php", text::repeat("<<<A\n", 40000)},
			{"/a.php", text::repeat("\"\\", 100000)}, {"/a.cpp", text::repeat("R\"a( )b\"\n", 40000)},
			{"/a.js", text::repeat("`\\", 100000)}, {"/a.js", text::repeat("\"\\", 100000)},
			{"/a.js", text::repeat("'\\\"\\", 60000)}, {"/a.js", text::repeat(" ? ", 60000)}};
		for(const auto& [path, content] : texts) {
			const Json input = Json::object({{path, hookChecks::replacing("x", content)}});
			checks.soonAnswerTo(path + " full of " + text::part(content, 0, 8), LINT, checks.projectEdit(input, "long"));
		}
		std::string lines;
		for(int number = 0; number < 60000; number++) lines += "    f" + std::to_string(number) + "();\n";
		const Json edit = checks.projectEdit(Json::object({{"/a.js", hookChecks::replacing(lines, lines)}}), "many");
		checks.answerTo(LINT, edit);
		const Json again = checks.soonAnswerTo("many findings, and as many replaced", LINT, edit);
		test.check("which are told", text::contains(again.plain(), "MUST FIX"), text::part(again.plain(), 0, 300));
		test.same("and noted once each", checks.lintState("many")["violations"]["/a.js"].size(), 60000);
	}

	// Twelve lines indented with spaces.
	std::string spacedLines() {
		std::string lines;
		for(int line = 0; line < 12; line++) lines += "    $x" + std::to_string(line) + " = " + std::to_string(line) + ";\n";
		return lines;
	}

	void shapesOfAnEdit(testCase& test) {
		const hookChecks checks = started(test);
		const std::string file = checks.projectFolder() + "/a.php";
		const Json ops = hookChecks::replacing("x", spacedLines());
		const Json named = Json::object({{"file", file}});
		const std::vector<std::pair<std::string, Json>> shapes = {
			{"a list", Json::object({{file, ops}})},
			{"JSON text", Json::object({{file, ops.plain()}})},
			{"a map under files", Json::object({{"files", Json::object({{file, ops}})}})},
			{"a map in JSON text under paths", Json::object({{"paths", Json::object({{file, ops}}).plain()}})},
			{"JSON text with a raw tab in it",
				Json::object({{file, "[{\"op\":\"replace\",\"anchor\":\"\tx\",\"with\":\"    y;\"}]"}})},
			{"a path relative to base", Json::object({{"base", checks.projectFolder() + "/"}, {"a.php", ops}})},
			{"one operation without a list", Json::object({{file, ops.at(0)}})},
			{"a list under edits, each with its file", Json::object({{"edits", Json::list({ops.at(0).with(named)})}})},
			{"one of these as JSON text", Json::object({{"edits", ops.at(0).with(named).plain()}})},
		};
		int number = 0;
		for(const auto& [what, input] : shapes) {
			const std::string session = "shape-" + std::to_string(++number);
			checks.says("an edit is linted that comes as " + what, LINT, checks.projectEdit(input, session), "MUST FIX");
			const Json state = checks.lintState(session);
			test.same("and is known by its path as " + what, state["touched"].fields().keys(), Json::list({file}));
		}
		const Json twice = Json::list({ops.at(0).with(named), ops.at(0).with(named)});
		checks.answerTo(LINT, checks.projectEdit(Json::object({{"edits", twice}}), "twice"));
		test.same("two edits of a file under edits add up", checks.lintState("twice")["touched"],
			Json::object({{file, 24}}));
		const std::string other = checks.projectFolder() + "/b.php";
		const std::string runTogether = ops.plain() + ", " + Json(other).plain() + ": " + ops.plain();
		checks.answerTo(LINT, checks.projectEdit(Json::object({{file, runTogether}}), "together"));
		test.same("files run together in the string of one are each linted, as ft_batch writes each",
			checks.lintState("together")["touched"], Json::object({{file, 12}, {other, 12}}));
		const Json deleting = Json::list({Json::object({{"op", "delete"}, {"anchor", "x"}})});
		checks.answerTo(LINT, checks.projectEdit(Json::object({{file, deleting}}), "delete"));
		test.same("a delete counts as a changed line", checks.lintState("delete")["touched"], Json::object({{file, 1}}));
	}

	// ft_batch's answer when it wrote one file and refused another.
	std::string halfDone(const std::string& written, const std::string& refused) {
		return Json::object({{"status", "failure"}, {"written", Json::list({Json::object({{"file", written}})})},
			{"failed", Json::list({Json::object({{"file", refused}})})}}).plain();
	}

	void editsHalfDoneOrRefused(testCase& test) {
		const hookChecks checks = started(test);
		const std::string file = checks.projectFolder() + "/a.php";
		const Json ops = hookChecks::replacing("x", spacedLines());
		const Json input = Json::object({{file, ops}});
		checks.says("an edit that wrote one file and was refused another is linted", LINT,
			checks.projectEdit(input, "half", halfDone(file, "/p/b.php")), "MUST FIX");
		const Json both = Json::object({{"base", checks.projectFolder()}, {"a.php", hookChecks::replacing("x", "\t$y = 1;")},
			{"b.php", ops}});
		checks.isQuiet("of such an edit the refused file is not", LINT,
			checks.projectEdit(both, "refused-one", halfDone("a.php", "b.php") + "\nnote: more"));
		test.same("nor does it count as touched", checks.lintState("refused-one")["touched"], Json::object({{file, 1}}));
		const Json files = Json::list({Json::object({{"file", file}})});
		const std::vector<std::pair<std::string, std::string>> answers = {
			{"a refused batch", Json::object({{"status", "failure"}, {"written", Json::list()}, {"failed", files}}).plain()},
			{"a dry run", Json::object({{"status", "success"}, {"dry", true}, {"would_write", files}}).plain()},
			{"a refused ft_write", "ft: /p/a.php already exists"}};
		for(const auto& [what, answer] : answers) {
			checks.isQuiet(what + " wrote nothing to lint", LINT, checks.projectEdit(input, "nothing", answer));
		}
		checks.says("a new file is linted", LINT, checks.projectEdit(input, "made", "/p/refused.php: created 1 line(s)"),
			"MUST FIX");
		const std::string state = checks.homeFolder() + "/.claude/clean-code-state";
		Strings modes;
		for(const std::string& path : {state, state + "/made.json"}) {
			const auto status = files::status(path);
			if(status) modes.push_back(text::format("%o", status->st_mode & 0777U));
		}
		test.same("only the owner can read what a session wrote", modes, Json::list({"700", "600"}));
	}

	void linksOfAnotherName(testCase& test) {
		const hookChecks checks = started(test);
		test.write("project/store/abc123", "    $x = 1;\n");
		test.makeLink("store/abc123", "project/conf.php");
		const Json input = Json::object({{"file", test.pathOf("project/conf.php")}, {"content", "    $x = 1;\n"}});
		checks.says("the name of a link tells the language", LINT, hookChecks::ftCall("ft_write", input, "linked"),
			"MUST FIX");
	}

	const testGroup GROUP("hooks", {{"rules of the house", rulesOfTheHouse}, {"text that is no code", textThatIsNoCode},
		{"style of the hooks", styleOfTheHooks}, {"text in a file", textInAFile}, {"shapes of an edit", shapesOfAnEdit},
		{"edits half done or refused", editsHalfDoneOrRefused}, {"links of another name", linksOfAnotherName}, {"long input", longInput}});
}
