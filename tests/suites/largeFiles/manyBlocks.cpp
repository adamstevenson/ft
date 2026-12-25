// Blocks, patterns and globs by the thousand. Each of these once took a time that grew with the square of their number,
// which is minutes at these sizes, so a call that takes too much of a processor is ended and fails.
#include "testCase.h"

namespace {
	constexpr programOptions IN_TIME() {
		return {.processorLimit = 30};
	}

	std::string numbered(const std::string& before, const std::string& after, long long count) {
		std::string lines;
		for(long long number = 0; number < count; number++) lines += before + std::to_string(number) + after + "\n";
		return lines;
	}

	void nestedDeclarations(testCase& test) {
		constexpr long long LEVELS = 40000;
		test.write("nested.scss", numbered(".a", " {", LEVELS) + text::repeat("}\n", LEVELS));
		test.answers("outline of nested rules", test.ft({"outline", "nested.scss"}, IN_TIME()), 0,
			"    1: .a0 {  (lines 1-80000)\n    2: .a1 {  (lines 2-79999)\n");
		test.write("nested.html", numbered("<section id=\"a", "\">", LEVELS) + text::repeat("</section>\n", LEVELS));
		test.answers("outline of nested elements", test.ft({"outline", "nested.html"}, IN_TIME()), 0,
			"    1: <section id=\"a0\">  (lines 1-80000)\n");
	}

	void unclosedDeclarations(testCase& test) {
		constexpr long long COUNT = 40000;
		test.write("open.html", numbered("<section id=\"a", "\">", COUNT));
		test.answers("outline of sections nothing closes", test.ft({"outline", "open.html"}, IN_TIME()), 0,
			"open.html: 40000 declarations in 40000 lines\n");
		test.write("open.sql", numbered("create table t", " (a int", COUNT));
		test.answers("outline of statements nothing ends", test.ft({"outline", "open.sql"}, IN_TIME()), 0,
			"create table t1 (a int  (lines 2-40000)\n");
	}

	// What a preprocessor or a stored program opens, and nothing ends.
	void openedAgainAndAgain(testCase& test) {
		constexpr long long COUNT = 40000;
		const std::vector<std::pair<std::string, std::string>> samples = {
			{"open.c", "#if A\n#define X\n#else\nint f() {\n"},
			{"macro.h", "#define A(x) \\\n"},
			{"noted.h", "#define A /* a\n"},
			{"substitution.sh", "a() {\n\tb=$(\n"},
			{"nested.sql", "CREATE PROCEDURE p IS\n  x NUMBER;\n  PROCEDURE q IS\n  y NUMBER;\n"},
			{"cases.sql", "CREATE PROCEDURE p()\nBEGIN\nSELECT CASE a\n"},
		};
		for(const auto& [name, opening] : samples) {
			test.write(name, text::repeat(opening, COUNT));
			test.answers("outline of " + name, test.ft({"outline", name}, IN_TIME()), 0, "declarations in");
		}
	}

	void nestedIndentation(testCase& test) {
		constexpr long long LEVELS = 4000;
		std::string content;
		for(long long level = 0; level < LEVELS; level++) content += text::repeat(" ", level) + "a:\n";
		test.write("nested.yaml", content);
		const programAnswer shown = test.ft({"show", "--around", "/^  a:/", "nested.yaml"}, IN_TIME());
		test.answers("show --around in nested keys", shown, 0, "nested.yaml: lines 3-4000 of 4000");
	}

	void branchesOfOneCase(testCase& test) {
		constexpr long long BRANCHES = 40000;
		test.write("case.rb", "case a\n" + numbered("when ", "\n  b", BRANCHES) + "end\n");
		test.answers("grep --block in a long case", test.ft({"grep", "--block", "--limit", "1", "case a", "case.rb"},
			IN_TIME()), 0, "1:case a\n2-when 0\n");
	}

	void commentsBeforeBrace(testCase& test) {
		test.write("notes.js", "function a()\n" + text::repeat("// note\n", 150000) + "{\n}\n");
		test.answers("outline of a function with a long comment before its brace",
			test.ft({"outline", "notes.js"}, IN_TIME()), 0, "function a()  (lines 1-150003)");
	}

	// What never closes, over and over in one line.
	void openedOnOneLine(testCase& test) {
		test.write("line.html", text::repeat("<!--", 200000));
		test.answers("def in one line of opened comments", test.ft({"def", "x", "line.html"}, IN_TIME()), 2,
			"no declaration of 'x'");
		const std::vector<std::pair<std::string, std::string>> openings = {{"line.sh", "<"}, {"line.js", "=/["}};
		for(const auto& [name, opening] : openings) {
			test.write(name, text::repeat(opening, 300000));
			const programAnswer shown = test.ft({"show", "--around", "/^/", name}, IN_TIME());
			test.answers("show --around in one line of " + opening, shown, 0, "lines 1-1 of 1");
		}
		// On a longer line the pattern came to its limit and gave up, which took less time.
		test.write("line.cs", text::repeat("1<<a ", 100000));
		test.answers("outline of one line of <<", test.ft({"outline", "line.cs"}, {.processorLimit = 10}), 2,
			"no declarations");
	}

	void repeatedPatterns(testCase& test) {
		test.write("one.txt", "word7\n");
		const std::string patterns = numbered("word", "", 20000);
		test.answers("grep for patterns given many times over",
			test.ft({"grep", "--queries", "one.txt"}, {.input = text::repeat(patterns, 100), .processorLimit = 30}), 0,
			"1:word7");
	}

	// More patterns than are kept compiled.
	void manyPatterns(testCase& test) {
		const std::string patterns = numbered("w", "[xy]", 600);
		const std::string lines = numbered("w9", ",b", 40000);
		test.write("lines.txt", lines + "\nw599x\n");
		test.write("lines.csv", "name,mark\n" + lines + "w599x,w1y\n");
		test.answers("grep --block for 600 patterns",
			test.ft({"grep", "--block", "--queries", "lines.txt"}, {.input = patterns, .processorLimit = 30}), 0,
			"40002:w599x");
		test.answers("grep for 600 patterns in a table",
			test.ft({"grep", "--queries", "lines.csv"}, {.input = patterns, .processorLimit = 30}), 0, "w599x,w1y");
	}

	void matchesInOneParagraph(testCase& test) {
		test.write("paragraph.txt", numbered("needle ", "", 300000));
		test.answers("a paragraph turned away is judged once",
			test.ft({"grep", "--block", "--where", "absent", "needle", "paragraph.txt"}, IN_TIME()), 2, "/absent/");
	}

	void longBraceList(testCase& test) {
		constexpr long long FILES = 12000;
		Strings names;
		for(long long number = 0; number < FILES; number++) names.push_back("f" + std::to_string(number));
		for(const std::string& name : names) test.write("many/" + name, "");
		test.write("many/f7", "x\n");
		test.answers("grep in the files of a long brace list",
			test.ft({"grep", "-c", "x", "many/{" + text::join(",", names) + "}"}, IN_TIME()), 0,
			"many/f7: 1 matching line");
	}

	const testGroup GROUP("largeFiles", {{"nested declarations", nestedDeclarations},
		{"declarations nothing closes", unclosedDeclarations},
		{"openings nothing ends", openedAgainAndAgain}, {"nested indentation", nestedIndentation},
		{"branches of one case", branchesOfOneCase}, {"comments before a brace", commentsBeforeBrace},
		{"what one line opens", openedOnOneLine}, {"repeated patterns", repeatedPatterns},
		{"many patterns", manyPatterns}, {"matches in one paragraph", matchesInOneParagraph},
		{"a long brace list", longBraceList}});
}
