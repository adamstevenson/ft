// The blocks around the matches of a search, those kept by a condition on the whole block, and the member around
// a line.
#include "searchChecks.h"

namespace {
	void longFile(testCase& test) {
		std::string functions;
		for(int number = 0; number < 10000; number++) {
			const std::string digits = std::to_string(number);
			functions += "function f" + digits + "() {\n\tif(a) {\n\t\tb();\n\t}\n\treturn " + digits + ";\n}\n";
		}
		test.write("many.js", functions);
		searchChecks::answersWithin(test, "the blocks of a long file", 3, {"grep", "--block", "return", "many.js"},
			"note: stopped at limit 100; raise limit to see more");
		searchChecks::answersWithin(test, "all of them", 3, {"grep", "--block", "--limit", "20000", "return", "many.js"},
			"10000 blocks");
	}

	void sharedLines(testCase& test) {
		test.write("nested.js", "function a() {\n\tif(b) {\n\t\tc();\n\t} else {\n\t\td();\n\t}\n}\n");
		test.same("a line two blocks share goes with the first of two as long",
			test.ft({"grep", "--block", "else", "nested.js"}).lines(),
			Strings{"1 block around the matches in nested.js", "2-\tif(b) {", "3-\t\tc();", "4:\t} else {"});
	}

	const std::string FIRST_WRITER = "func (a *A) Close() {";

	void writeWriters(testCase& test) {
		test.write("writers.go", FIRST_WRITER + "\n\tflush()\n\tclose()\n}\n\nfunc (b *B) Close() {\n\tclose()\n}\n");
	}

	// Conditions on a whole block, which ask for the one that lacks something.
	void conditions(testCase& test) {
		writeWriters(test);
		test.same("where_not with block drops the blocks that hold it on any line",
			test.ft({"grep", "--block", "--where-not", "flush", "Close\\(", "writers.go"}).lines(),
			Strings{"1 of 2 blocks around the matches in writers.go (where not /flush/)", "6:func (b *B) Close() {",
				"7-\tclose()", "8-}"});
		test.same("where keeps them alone",
			test.ft({"grep", "--block", "--where", R"(^\s+FLUSH\(\)$)", "-i", R"(close\(\) \{)", "writers.go"}).lines(),
			Strings{R"(1 of 2 blocks around the matches in writers.go (where /^\s+FLUSH\(\)$/))", "1:" + FIRST_WRITER,
				"2-\tflush()", "3-\tclose()", "4-}"});
		test.answers("no block left is told with how many there were",
			test.ft({"grep", "--block", "--where", "sync", "Close\\(", "writers.go"}), 2,
			"none of the 2 blocks around the matches of Close\\( in writers.go is kept (where /sync/)");
		test.same("a block is counted once, however many matches it holds",
			test.ft({"grep", "--block", "--where-not", "flush", "lose\\(", "writers.go"}).lines()[0],
			"1 of 2 blocks around the matches in writers.go (where not /flush/)");
		test.answers("log fields judge no block",
			test.ft({"grep", "--block", "--where", "status>=500", "Close", "writers.go"}), 1,
			"log fields such as status>=500 are read from a line, so they do not go with block; give a PCRE");
	}

	void conditionsAtTheLimit(testCase& test) {
		writeWriters(test);
		test.same("at the limit the blocks not reached are not counted",
			test.ft({"grep", "--block", "--limit", "1", "--where", "close", "Close\\(", "writers.go"}).lines()[0],
			"1 block around the matches in writers.go (where /close/)");
		test.same("dropped blocks after the last one kept are not past the limit",
			test.ft({"grep", "--block", "--limit", "1", "--where", "flush", "Close\\(", "writers.go"}).lines(),
			Strings{"1 of 2 blocks around the matches in writers.go (where /flush/)", "1:" + FIRST_WRITER, "2-\tflush()",
				"3-\tclose()", "4-}"});
	}

	void blocksInBlocks(testCase& test) {
		test.write("inner.js", "function outer() {\n\tflush();\n\tfunction inner() {\n\t\tdone();\n\t}\n\tdone();\n}\n");
		test.same("one inside a dropped block is still judged",
			test.ft({"grep", "--block", "--where-not", "flush", "function|done", "inner.js"}).lines(),
			Strings{"1 of 2 blocks around the matches in inner.js (where not /flush/)", "3:\tfunction inner() {",
				"4:\t\tdone();", "5-\t}"});
		test.same("several patterns print a block once, each matching line marked",
			test.ft({"grep", "--queries", "--block", "inner.js"}, {.input = "done\nflush\nfunction outer\n"}).all(),
			"3 patterns: 1 block around the matches in inner.js\n1:function outer() {\n2:\tflush();\n"
			"3-\tfunction inner() {\n4:\t\tdone();\n5-\t}\n6:\tdone();\n7-}\n");
	}

	// The member a line of a class belongs to.
	void membersAround(testCase& test) {
		test.write("members.php", "<?php\nclass Members {\n\tconst LIMITS = [\n\t\t'low' => 1,\n\t\t'high' => 9,\n\t];\n\n"
			"\t// Reads the first\n\t// of them.\n\tfunction first() {\n\t\treturn 1;\n\t}\n\n\tpublic $last = 2;\n}\n");
		const std::vector<std::pair<std::string, std::string>> members = {{"Reads the first", "8-12"}, {"of them", "8-12"},
			{"last = ", "14-14"}, {"high", "3-6"}, {"return 1", "10-12"}, {"class Members", "2-15"}};
		for(const auto& [sought, lines] : members) {
			test.answers("around '" + sought + "' gives its member", test.ft({"show", "--around", sought, "members.php"}), 0,
				"members.php: lines " + lines + " of 15");
		}
	}

	struct soughtBlock {
		std::string file;
		std::string content;
		std::string sought;
		std::string lines;
	};

	void firstLinesOfBlocks(testCase& test) {
		const std::string card = "export function Panel() {\n\treturn (\n\t\t<Card\n\t\t\ttitle={first('Brand')}\n\t\t\thidden\n"
			"\t\t\tonOpen={() => {\n\t\t\t\topen(1);\n\t\t\t}}\n\t\t\tlabel={second('One')}\n\t\t/>\n\t);\n}\n";
		const std::vector<soughtBlock> blocks = {
			{"a.cpp", "namespace {\n#ifdef __linux__\n\tvoid stop() {\n\t\thalt(1);\n\t}\n#endif\n\n\tvoid other() {\n"
				"\t\thalt(2);\n\t}\n}\n", "halt\\(2", "8-10"},
			{"b.h", "namespace std {\n_GLIBCXX_BEGIN\n\n  struct one {\n    int size;\n  };\n}\n", "size", "4-6"},
			{"a.jsx", card, "second", "9-9"}, {"a.jsx", card, "open\\(1", "6-8"}};
		for(const soughtBlock& block : blocks) {
			test.write(block.file, block.content);
			const Strings lines = test.ft({"grep", "--block", block.sought, block.file}).lines();
			const std::string shown = std::to_string(text::toInteger(lines[1])) + "-"
				+ std::to_string(text::toInteger(lines.back()));
			test.same("the block of " + block.sought, shown, block.lines);
		}
		test.write("indented.php", "<?php\n\n\tclass one {\n\t\tpublic $size = 1;\n\n\t\t// How heavy.\n"
			"\t\tpublic $weight = 2;\n\n\t\tpublic $colour = 3;\n\t}\n");
		test.answers("<?php is no part of what follows it", test.ft({"show", "--around", "weight", "indented.php"}), 0,
			"indented.php: lines 6-7 of 10");
	}

	void endsOfPrograms(testCase& test) {
		test.write("p.sql", "CREATE OR REPLACE PROCEDURE outer_one IS\n  PROCEDURE inner_one IS\n  BEGIN\n    NULL;\n  END;\n"
			"BEGIN\n  inner_one;\n  COMMIT;\nEND;\n/\n");
		test.answers("a procedure goes on behind one inside it", test.ft({"def", "outer_one", "p.sql"}), 0, "L1-9");
		test.write("a.rb", "class Cart\n  def add(name)\n    @items<<Item.new(name)\n    @items <<Item.new(name)\n  end\n\n"
			"  def total\n    1\n  end\nend\n");
		test.answers("a method that adds to a list ends at its end", test.ft({"def", "add", "a.rb"}), 0, "L2-5");
	}

	const testGroup GROUP("search", {{"the blocks of a long file", longFile}, {"a line two blocks share", sharedLines},
		{"conditions on a block", conditions}, {"conditions on a block at the limit", conditionsAtTheLimit},
		{"blocks in blocks", blocksInBlocks}, {"the member around a line", membersAround},
		{"first lines of blocks", firstLinesOfBlocks}, {"ends of programs", endsOfPrograms}});
}
