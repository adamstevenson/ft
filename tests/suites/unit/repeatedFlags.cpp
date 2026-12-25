// A flag that is given twice on the command line: two different values are refused, as only one of them could count.
#include "files.h"
#include "testCase.h"

namespace {
	void lists(testCase& test) {
		for(const char* name : {"a.c", "b.tmp", "c.bak"}) test.write(std::string("folder/") + name, "word\n");
		test.answers("two globs are to be one list",
			test.ft({"grep", "-r", "--include", "*.c", "--include", "*.txt", "word", "folder"}), 1,
			"--include is given twice; give one list: --include '*.c,*.txt'");
		test.answers("before anything is deleted",
			test.ft({"rm", "--recursive", "--name", "*.tmp", "--name", "*.bak", "folder"}), 1, "--name is given twice");
		test.check("so both files are there", files::isFile("folder/b.tmp") && files::isFile("folder/c.bak"));
	}

	void singleValues(testCase& test) {
		test.write("a.txt", "word\nword\nword\n");
		test.answers("two numbers are named both", test.ft({"grep", "--limit", "1", "--limit", "5", "word", "a.txt"}), 1,
			"--limit is given twice, as '1' and as '5'");
		test.answers("the same value twice is one", test.ft({"grep", "--limit", "5", "--limit", "5", "word", "a.txt"}), 0,
			"word");
		test.answers("and a flag without a value may be repeated", test.ft({"grep", "-i", "-i", "WORD", "a.txt"}), 0,
			"word");
	}

	const testGroup GROUP("unit", {{"a list flag given twice", lists}, {"another flag given twice", singleValues}});
}
