// How a pattern is read, what a search says of its near misses, and the other names of what it looks for.
#include "searchChecks.h"
#include "testArchives.h"

#include <unistd.h>

namespace {
	// Checks that the answer does not hold the words.
	void lacks(testCase& test, const std::string& label, const programAnswer& answer, std::string_view words) {
		test.check(label, !text::contains(answer.all(), words), answer.all());
	}

	void compiling(testCase& test) {
		test.write("app.txt", searchChecks::errorLog());
		test.answers("a bad pattern has its reason and place", test.ft({"grep", "a(b", "app.txt"}), 1,
			"bad pattern: a(b: Compilation failed: missing closing parenthesis at offset 3");
		test.write("calls.txt", "total(1)\ntotal[2]\n");
		test.answers("doubled backslashes that do not compile are read as single",
			test.ft({"grep", R"(total\\(\\d)", "calls.txt"}), 0, "1 matching line in calls.txt");
		test.answers("doubled backslashes read as single may find nothing",
			test.ft({"grep", "--queries", "app.txt"}, {.input = "nowhere\\\\(\\\\d\n"}), 2, "no match for nowhere");
		test.write("indents.txt", "  deep\ndeep\n");
		const programAnswer spaced = test.ft({"grep", "--queries", "indents.txt"}, {.input = "  deep\r\n\n"});
		test.same("a pattern of several keeps its spaces", Strings{std::to_string(spaced.exit), spaced.all()},
			Strings{"0", "1 matching line in indents.txt\n1:  deep\n"});
	}

	void countsInPatterns(testCase& test) {
		test.write("counted.txt", "took 123ms\ntook 12ms\nab{,3}\n");
		const std::vector<std::pair<std::string, std::string>> patterns = {{R"(took \d{3}ms)", "1 matching line"},
			{R"(to{1,2}k \d+)", "2 matching lines"}, {"x{0}took", "2 matching lines"}, {"tooks{0,2}", "2 matching lines"},
			{R"(ab\{,3\})", "1 matching line"}};
		for(const auto& [pattern, count] : patterns) {
			test.answers("a count is read: " + pattern, test.ft({"grep", pattern, "counted.txt"}), 0, count + " in counted.txt");
		}
	}

	void answersOfNothing(testCase& test) {
		test.write("list.yml", "- name: thumbs\n  size: 1\n- name: mailer\n  size: 2\n");
		test.answers("no line without a match means every line matches", test.ft({"grep", "-v", "size|name", "list.yml"}), 2,
			"every line of list.yml matches size|name");
		const std::string own = std::to_string(::getpid());
		test.answers("a process's environment is read elsewhere", test.ft({"grep", "PATH", "/proc/" + own + "/environ"}), 2,
			"ft_env pid=" + own);
		std::string orders = "order_id,status,qty\n";
		for(int number = 0; number < 20; number++) orders += std::to_string(number) + ",200,3\n";
		test.write("orders.csv", orders);
		test.answers("a total is proposed of amounts, not of ids", test.ft({"show", "orders.csv"}), 0,
			"ft_table where=, by= and sum=qty count");
	}

	// What a pattern wants on the next line.
	void nextLines(testCase& test) {
		test.write("list.yml", "- name: thumbs\n  size: 1\n- name: mailer\n  size: 2\n");
		lacks(test, "a next line that does not hold what is wanted is not pointed to",
			test.ft({"grep", R"(^\s*(mailer|thumbs):)", "list.yml"}), "on the next line");
		test.write("call.js", "notify\nrest();\n");
		lacks(test, "nor for a pattern with no group", test.ft({"grep", "notify\\(", "call.js"}), "on the next line");
		test.write("split.js", "return notify\n\t(first);\n");
		test.answers("one that does is", test.ft({"grep", "notify\\(", "split.js"}), 2, "on the next line");
	}

	// Near misses of one side of a pattern.
	void nearMisses(testCase& test) {
		test.write("sides/a.js", "load(1);\nload(2);\nsave();\n");
		test.write("sides/b.js", "\t// load the rest\nconst first = load;\n");
		test.answers("each side of a | has its near misses, shown from the start of the line",
			test.ft({"grep", "-r", "load\\(|save", "sides"}), 0,
			"; 2 more lines hold \"load\" but not load\\(, e.g. sides/b.js:1 \"// load the rest\"; "
			"widen the pattern to take them");
		test.answers("so has a call sought alone", test.ft({"grep", "-r", "load\\(", "sides"}), 0,
			"; 2 more lines hold \"load\" but not load\\(, e.g. sides/b.js:1");
		test.write("longer/a.js", "load(1);\nreload();\nupload = 1;\n");
		lacks(test, "a longer word is no near miss", test.ft({"grep", "-r", "load\\(1|save", "longer"}), "but not");
		lacks(test, "a side that is text alone has none", test.ft({"grep", "-r", "\\bfirst\\b|save", "sides"}), "but not");
		test.write("sides/many.js", text::repeat("function other() {}\n", 30) + "function wanted() {}\n");
		lacks(test, "nor one that asks for one of many",
			test.ft({"grep", "-r", "function\\s+wanted|save", "sides"}), "but not");
	}

	// A name declared, used and renamed.
	void declaredAndRenamed(testCase& test) {
		test.write("names/one.php", "<?php\nclass One {\n\tfunction rate() { return 1; }\n"
			"\tfunction total() { return $this->other->rate(); }\n}\n");
		test.write("names/two.php", "<?php\nclass Two {\n\tfunction rate() { return 2; }\n}\n");
		test.answers("a file that declares the name and uses it too is named with the line",
			test.ft({"grep", "-r", "rate", "names"}), 0, "; files that declare it use it too: names/one.php:4");
		test.write("aliases/live.php", "<?php\nuse App\\Source as Contract;\n\nclass Live implements Contract {}\n");
		test.write("aliases/other.php", "<?php\nclass Other implements\n\tSource {}\n");
		const std::string renamed = "note: 1 line gives Source another name: aliases/live.php:2 \"Source as Contract\", "
			"used there at line 4 \"class Live implements Contract {}\"";
		test.answers("another name is followed in its file",
			test.ft({"grep", "-r", "implements.*Source|Source", "aliases"}), 0, renamed);
		test.answers("by a search over lines too",
			test.ft({"grep", "-r", "--multiline", "implements\\s+Source", "aliases"}), 0, renamed);
	}

	void otherNames(testCase& test) {
		test.write("names.js", "// import total as sum\nconst words = 'total as text';\ntotal(1);\n");
		lacks(test, "another name in a comment or a string is none", test.ft({"grep", "total", "names.js"}), "another name");
		test.write("renamed.js", "import {total as sum} from './a.js';\ntotal(1);\n");
		test.answers("one in code is", test.ft({"grep", "total", "renamed.js"}), 0, "another name");
		for(const std::string& line : Strings{"session 4 started as user4", "$size = started as int;",
			"export const n = started as number;"}) {
			test.write("naming/cast.txt", line + "\nstarted\n");
			lacks(test, "no other name: " + line, test.ft({"grep", "started", "naming/cast.txt"}), "another name");
		}
		for(const std::string& line : Strings{"SELECT o.id FROM started AS s", "LEFT OUTER JOIN started s2 JOIN started AS s",
			"export { started as s };", "\tstarted as s,", "with started as s:", "pub use a::started as s;"}) {
			test.write("naming/other.txt", line + "\nstarted\n");
			test.answers("another name: " + line, test.ft({"grep", "started", "naming/other.txt"}), 0,
				"1 line gives started another name");
		}
	}

	// How long it takes to look for them.
	void otherNamesInTime(testCase& test) {
		std::string renames;
		for(int number = 0; number < 12000; number++) {
			renames += "import {Total as Sum" + std::to_string(number) + "} from './a.js';\n";
		}
		test.write("naming/uses.js", renames + "Total(1);\n");
		searchChecks::answersWithin(test, "only the names shown are looked for", 3, {"grep", "Total", "naming/uses.js"},
			"12000 lines give Total another name");
		test.write("naming/large.js.gz",
			testArchives::gzip("import {Total as Sum} from './a.js';\n" + text::repeat("more();\n", 200000)));
		lacks(test, "a compressed file is as large as its text",
			test.ft({"grep", "Total", "naming/large.js.gz"}), "another name");
	}

	const testGroup GROUP("search", {{"patterns that do not compile", compiling},
		{"counts in a pattern", countsInPatterns}, {"answers of nothing", answersOfNothing},
		{"a pattern that goes on over the line", nextLines}, {"near misses", nearMisses},
		{"a name declared, used and renamed", declaredAndRenamed}, {"other names", otherNames},
		{"other names in a long file", otherNamesInTime}});
}
