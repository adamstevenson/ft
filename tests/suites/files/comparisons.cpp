// What ls and diff once got wrong.
#include "fileTrees.h"
#include "regex.h"

namespace {
	using namespace fileTrees;

	void oldFiles(testCase& test) {
		constexpr long long SECONDS_PER_YEAR = 86400 * 365;
		make(test, "old", {{"zero", "x"}, {"before", "x"}});
		test.setTime("old/zero", 0);
		test.setTime("old/before", -SECONDS_PER_YEAR);
		test.answers("ls lists files dated 1970 or earlier", test.ft({"ls", "old"}), 0, "2 files, 2 bytes");
	}

	// The glob ls proposes for a name in another case reads the bracket expressions of the one given as fnmatch does, and
	// leaves those of all but some characters as they are.
	void bracketsInAnyCase(testCase& test) {
		make(test, "cased", {{"ab.CR2", "x"}});
		const std::vector<std::pair<std::string, std::string>> proposed = {
			{"[!]q]b.cr2", "[!]q][bB].[cC][rR]2"}, {"[^]q]b.cr2", "[^]q][bB].[cC][rR]2"},
			{"[]a]b.cr2", "[]aA][bB].[cC][rR]2"}, {"[[:alpha:]q]b.cr2", "[[:alpha:]qQ][bB].[cC][rR]2"},
			{"[\\]a]b.cr2", R"([\\]aA][bB].[cC][rR]2)"}};
		for(const auto& [glob, folded] : proposed) {
			test.answers("brackets are read in " + glob, test.ft({"ls", "cased/" + glob}), 1,
				"files=[\"cased/" + folded + "\"] selects them");
		}
	}

	void changesInRepository(testCase& test) {
		const std::string path = make(test, "repository", {{"old.txt", text::repeat("line\n", 20)}, {"d/kept", "k"},
			{"d/e/kept", "k"}, {".gitignore", "ignored\n"}});
		programAnswer::ofShell("git init -q . && git add . && git -c user.name=a -c user.email=a@example.com commit -qm x"
			" && mv old.txt new.txt && git add -N new.txt", {.folder = path});
		test.write("repository/d/kept", "changed");
		test.write("repository/d/e/kept", "changed");
		test.write("repository/d/fresh/one", "x");
		test.write("repository/d/ignored", "x");
		const std::string listed = test.ft({"ls", "repository"}).all();
		test.check("a rename in the working tree is not staged",
			regex::matches(R"(~new\.txt.*\[(?!staged)~)", listed) && !text::contains(listed, "staged]"), listed);
		test.check("a folder counts the changes at any depth, ignored ones left out",
			text::contains(listed, "repository/d/  [3 changed inside]"), listed);
	}

	void indentation(testCase& test) {
		make(test, "diff", {{"a.yaml", "db:\n  host: a\nport: 1\n"}, {"b.yaml", "db:\n  host: a\n  port: 1\n"},
			{"a.py", "if x:\n    a()\n    b()\n"}, {"b.py", "if x:\n    a()\nb()\n"}, {"c.py", "if x:  \n    a()\n    b()\n"},
			{"a.txt", "x\n  y\n"}, {"b.txt", "x\n    y\n"}});
		const programAnswer yaml = test.ft({"diff", "diff/a.yaml", "diff/b.yaml"});
		test.answers("diff names a YAML key that moved by its indentation", yaml, 0, "only in diff/b.yaml: db.port");
		test.answers("and says that it did", yaml, 0, "also: indentation width on 1 line (3)");
		test.answers("it shows a Python line that left its block", test.ft({"diff", "diff/a.py", "diff/b.py"}), 0, "\n+b()");
		test.answers("spaces at the end of a line change no program", test.ft({"diff", "diff/a.py", "diff/c.py"}), 0,
			"have the same text");
		test.answers("nor does an indentation other text", test.ft({"diff", "diff/a.txt", "diff/b.txt"}), 0,
			"have the same text");
	}

	void hiddenValues(testCase& test) {
		make(test, "diff", {{"a.json", R"({"a":1,"b":3,"a":2})" "\n"}, {"b.json", R"({"a":9,"b":3,"a":2})" "\n"},
			{"a.ini", "x=1\ny=3\nx=2\n"}, {"b.ini", "x=9\ny=3\nx=2\n"}});
		const std::vector<std::pair<std::string, std::string>> shownLines = {{"json", R"(+{"a":9)"}, {"ini", "+x=9"}};
		for(const auto& [kind, line] : shownLines) {
			const programAnswer answer = test.ft({"diff", "diff/a." + kind, "diff/b." + kind});
			test.answers("a value of " + kind + " that a later one hides is shown", answer, 0, line);
			test.check("and the data are not called the same", !text::contains(answer.all(), "hold the same"), answer.all());
		}
	}

	void checkDeepYaml(testCase& test, const std::string& kind, const std::string& before, const std::string& after) {
		test.write("deepA.yaml", before + "0" + after + "\n");
		test.write("deepB.yaml", before + "1" + after + "\n");
		test.answers("YAML of 50,000 " + kind + " levels is compared by key",
			test.ft({"diff", "deepA.yaml", "deepB.yaml"}), 0,
			"differ as YAML data in 1 leaf");
	}

	void deepYaml(testCase& test) {
		constexpr long long LEVELS = 50000;
		checkDeepYaml(test, "flow", "a: " + text::repeat("[", LEVELS), text::repeat("]", LEVELS));
		checkDeepYaml(test, "block", text::repeat("- ", LEVELS), "");
	}

	void deepPair(testCase& test) {
		const std::string below = text::repeat("/a", 300);
		for(int number = 0; number < 1000; number++) test.write("left" + below + "/f" + std::to_string(number), "");
		test.write("right" + below + "/other", "");
		const programAnswer answer = test.ft({"diff", "left", "right"});
		test.answers("two folders with 1,000 files 300 levels down are compared", answer, 0,
			"1000 only in left, 1 only in right");
		test.inTime("without a look at each folder above each file", answer, 1.5);
	}

	void longList(testCase& test) {
		std::string list;
		for(int number = 0; number < 8000; number++) list += "a[] = " + std::to_string(number) + "\n";
		test.write("one.ini", list);
		test.write("two.ini", list + "a[] = 1\n");
		const programAnswer answer = test.ft({"diff", "one.ini", "two.ini"});
		test.answers("a list of 8,000 lines in an INI file is compared", answer, 0, "only in two.ini: [a] 8000");
		test.inTime("without a look at the whole list for each", answer, 2);
	}

	const testGroup GROUP("files", {{"files dated 1970", oldFiles}, {"brackets in any case", bracketsInAnyCase},
		{"changes in a repository", changesInRepository},
		{"indentation compared", indentation}, {"values a later one hides", hiddenValues}, {"deep YAML", deepYaml},
		{"folders deep down compared", deepPair}, {"a long list in an INI file", longList}});
}
