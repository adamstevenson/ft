// What looks like a declaration in a comment, a docstring, a here-document or another long text declares nothing.
#include "regex.h"
#include "testCase.h"

namespace {
	struct sample {
		std::string file;
		std::string content;
		// The line numbers outline lists.
		std::string listed;
	};

	const std::vector<sample> SAMPLES = {
		{"a.php", "<?php\n/*\nfunction load($path) {\n\treturn 1;\n}\n*/\nclass Page {\n"
			"\tpublic function load(string $path): string {\n\t\treturn $path;\n\t}\n}\n"
			"$script = <<<JS\nfunction load(a) {\n}\nJS;\nfunction last() {\n}\n", "7 8 16"},
		{"page.php", "<p>Don't</p>\n<script>\nfunction shown() {\n}\n</script>\n<?php\nfunction inner() {\n}\n", "3 7"},
		{"part.class", "function bare() {\n\treturn 'x';\n}\nfunction next() {\n}\n", "1 4"},
		{"c.py", "class Loader:\n    \"\"\"Reads files.\n\n    Subclass it when the\n    class needs other files.\n    \"\"\"\n"
			"    def load(self):\n        pass\n", "1 7"},
		{"a.cpp", "/*\nint total(int a) {\n\treturn a;\n}\n*/\nint total(int a) {\n\treturn a + 1;\n}\n", "6"},
		{"a.ts", "const page = `\nfunction hidden() {\n}\n${items.map(function shown(item) {\n\tfunction inside() {\n\t}\n"
			"})}\n`;\nfunction last() {\n}\n", "1 5 9"},
		{"a.scss", "/*\n.old {\n}\n*/\n.new {\n}\n", "5"},
		{"a.html", "<body>\n<!--\n<section id=\"old\">\n</section>\n-->\n<section id=\"new\" title=\"image/*\">\n<p>Don't `</p>\n"
			"</section>\n<footer>\n</footer>\n</body>\n", "1 6 9"},
		{"a.sh", "cat <<EOF\nfunction hidden() {\n}\nEOF\nshown() {\n\techo \"it's\"\n}\n", "5"},
		{"a.sql", "/*\nCREATE TABLE old (id INT);\n*/\nDELIMITER $$\nCREATE PROCEDURE one()\nBEGIN\nEND$$\n"
			"CREATE PROCEDURE two()\nBEGIN\nEND$$\n", "5 8"},
		{"paths.sql", "INSERT INTO paths VALUES ('C:\\temp\\');\nCREATE TABLE users (id int);\n"
			"INSERT INTO paths VALUES ('D:\\data\\');\nCREATE TABLE orders (id int);\n", "2 4"},
		{"work.sql", "INSERT INTO #work VALUES ('one\ntwo');\nCREATE TABLE users (id int);\n"
			"INSERT INTO #work VALUES ('three\nfour');\nCREATE TABLE orders (id int);\n", "3 6"},
		{"tags.jsx", "export function One() {\n\treturn <p>Put images in src/* first.</p>;\n}\n"
			"export function Two() {\n\treturn load/* it */();\n}\n/* the third */\nexport function Three() {\n}\n", "1 4 8"},
		{"cases.js", "switch(kind) {\n\tdefault: handler = function() {\n\t};\n}\n"
			"const map = {\n\tdefault: function() {\n\t},\n};\n", "5 6"},
		// Its quote is never closed, so it may have been misread.
		{"open.js", "function first() {\n}\nconst text = `\nfunction second() {\n}\n", "1 3 4"},
	};

	void leftOutOfOutlines(testCase& test) {
		for(const sample& sample : SAMPLES) {
			test.write(sample.file, sample.content);
			Strings listed;
			for(const std::string& line : test.ft({"outline", sample.file}).lines()) {
				if(const auto found = regex::first("~^\\s*(\\d+):~", line)) listed.push_back((*found)[1]);
			}
			test.same("outline of " + sample.file, text::join(" ", listed), sample.listed);
		}
	}

	void commentsAmongParameters(testCase& test) {
		test.write("h.php", "<?php\nfunction foo($a /* first\n   param */, $b)\n{\n\tif (bar($a)) {\n\t\treturn 1;\n\t}\n}\n");
		test.answers("a header goes on behind a comment", test.ft({"outline", "h.php"}), 0,
			"2: function foo($a /* first param */, $b)  (lines 2-8)");
		test.write("h.py", "def three(a, b=\"\"\"z\n\"\"\"):\n    return (a)\n");
		test.answers("and behind a text", test.ft({"outline", "h.py"}), 0, "1: def three(a, b=\"\"\"z \"\"\"):");
	}

	void leftOutOfDef(testCase& test) {
		test.write("a.php", SAMPLES[0].content);
		const programAnswer load = test.ft({"def", "load", "a.php"});
		test.answers("def reads the declaration in the code", load, 0, "load, 3 line(s), L8-10");
		test.answers("and tells of those that are not", load, 0, "in a comment or a text also at L3, L13");
		test.write("old.php", "<?php\n/*\nfunction gone() {\n\treturn 1;\n}\n*/\n");
		const programAnswer gone = test.ft({"def", "gone", "old.php"});
		test.answers("where there is no other it is shown", gone, 0, "3:function gone() {\n4:\treturn 1;\n5:}\n");
		test.answers("and what it is is said", gone, 0,
			"note: it stands in a comment or a text, and no other declaration of 'gone' was found");
	}

	void leftOutOfAnIndex(testCase& test) {
		test.write("tree/a.cpp", SAMPLES[4].content);
		test.answers("index lists what the code declares", test.ft({"index", "tree"}), 0, "1 declaration in 1 code file");
	}

	const testGroup GROUP("search", {{"commented-out code in an outline", leftOutOfOutlines},
		{"comments among parameters", commentsAmongParameters},
		{"commented-out code and def", leftOutOfDef}, {"commented-out code in an index", leftOutOfAnIndex}});
}
