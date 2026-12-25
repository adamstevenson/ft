// A UTF-8 byte order mark is not seen in a file, so an edit of the first line keeps it where it is.
#include "editChecks.h"

namespace {
	using namespace editChecks;

	const std::string MARK = "\xEF\xBB\xBF";
	const std::string CONTENT = MARK + "alpha\nbeta\n";

	void batches(testCase& test) {
		test.same("a line address keeps the mark", batched(test, CONTENT, {{"replace L1", "ALPHA"}}),
			MARK + "ALPHA\nbeta\n");
		test.same("a pattern sees the line without it",
			batched(test, CONTENT, {{"replace re", "^alpha$"}, {"with", "x"}}), MARK + "x\nbeta\n");
		test.same("a deleted first line leaves no empty one", batched(test, CONTENT, {{"delete", "alpha"}}),
			MARK + "beta\n");
		test.same("nor in a file with CRLF", batched(test, MARK + "alpha\r\nbeta\r\n", {{"delete", "alpha"}}),
			MARK + "beta\r\n");
		test.same("an anchor below it is as before", batched(test, CONTENT, {{"replace", "beta"}, {"with", "BETA"}}),
			MARK + "alpha\nBETA\n");
	}

	void namedMark(testCase& test) {
		test.same("an anchor that holds the mark finds it", batched(test, CONTENT,
			{{"replace", MARK + "alpha"}, {"with", MARK + "ALPHA"}}), MARK + "ALPHA\nbeta\n");
		test.same("and takes it out", batched(test, CONTENT, {{"replace", MARK + "alpha"}, {"with", "alpha"}}),
			"alpha\nbeta\n");
		test.same("so does a pattern", replaced(test, CONTENT, {"rereplace", "^\\x{FEFF}", ""}), "alpha\nbeta\n");
		for(const std::string pattern : {"\\xEF\\xBB\\xBF", "^\\x{0feff}", "^\\xef\\xbb\\xbf"}) {
			test.same("so does " + pattern, replaced(test, CONTENT, {"rereplace", pattern, ""}), "alpha\nbeta\n");
		}
		test.same("and its bytes in a batch", batched(test, CONTENT,
			{{"replace re", "^\\xEF\\xBB\\xBFalpha"}, {"with", "x"}}), "x\nbeta\n");
		test.same("a replacement that starts with the mark does not double it",
			batched(test, CONTENT, {{"replace L1", MARK + "ALPHA"}}), MARK + "ALPHA\nbeta\n");
	}

	void replacements(testCase& test) {
		test.same("rereplace takes the line to start behind the mark",
			replaced(test, CONTENT, {"rereplace", "^", "# "}), MARK + "# alpha\n# beta\n");
		test.same("with a window too",
			replaced(test, CONTENT, {"rereplace", "--window", "2", "^(alpha)\\n(beta)$", "$2 $1"}), MARK + "beta alpha\n");
		test.same("and over the whole file", replaced(test, CONTENT, {"rereplace", "-s", "^a.*b", "B"}),
			MARK + "Beta\n");
	}

	void setLines(testCase& test) {
		test.write("marked.txt", CONTENT);
		test.ft({"setlines", "marked.txt", "1", "1"}, {.input = "ALPHA\n"});
		test.same("setlines keeps the mark", test.read("marked.txt"), MARK + "ALPHA\nbeta\n");
		test.ft({"setlines", "marked.txt", "1", "2"}, {.input = MARK + "a\nb\n"});
		test.same("and does not double it", test.read("marked.txt"), MARK + "a\nb\n");
	}

	void rewrites(testCase& test) {
		test.write("marked.txt", CONTENT);
		test.answers("a rewrite that keeps the mark says so",
			test.ft({"write", "--force", "marked.txt"}, {.input = "new\n"}), 0,
			"the file starts with a byte order mark, as it did before");
		test.same("and does", test.read("marked.txt"), MARK + "new\n");
		const programAnswer own = test.ft({"write", "--force", "marked.txt"}, {.input = MARK + "newer\n"});
		test.check("one that brings its own does not double it", test.read("marked.txt") == MARK + "newer\n"
			&& !own.says("byte order mark"), own.all());
		const programAnswer script = test.ft({"write", "--force", "marked.txt"}, {.input = "#!/bin/sh\necho\n"});
		test.check("a program starts with its #!", test.read("marked.txt") == "#!/bin/sh\necho\n"
			&& !script.says("byte order mark"), script.all());
	}

	const testGroup GROUP("edit", {{"a byte order mark in a batch", batches},
		{"a byte order mark that is named", namedMark}, {"a byte order mark and replace", replacements},
		{"a byte order mark and setlines", setLines}, {"a byte order mark and write", rewrites}});
}
