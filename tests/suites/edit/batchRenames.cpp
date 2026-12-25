// A batch that renames something in several files named without a folder.
#include "testCase.h"

namespace {
	const programOptions RENAMING = {.input = "@@ft-0123456789ab@@ replace all\nloadAll\n"
		"@@ft-0123456789ab@@ with\nloadEach\n@@ft-0123456789ab@@\n", .processorLimit = 10};

	void writeFiles(testCase& test) {
		test.write("a.txt", "call loadAll here\n");
		test.write("b.txt", "and loadAll there\n");
		test.write("c.txt", "x = loadAll\n");
		test.write("d/e.txt", "y = loadAll\n");
	}

	void bareNames(testCase& test) {
		writeFiles(test);
		const programAnswer renamed = test.ft({"batch", "a.txt", "b.txt"}, RENAMING);
		test.answers("files named without a folder are written", renamed, 0, "loadEach");
		test.check("and the ones beside them that keep the name are told",
			text::contains(renamed.all(), "c.txt:1 `x = loadAll`") && text::contains(renamed.all(), "d/e.txt:1"), renamed.all());
	}

	void mixedNames(testCase& test) {
		writeFiles(test);
		test.answers("one by its name and one in a folder", test.ft({"batch", "a.txt", "d/e.txt"}, RENAMING), 0,
			"loadEach");
		test.answers("one by its name and one by its whole path",
			test.ft({"batch", "b.txt", test.pathOf("c.txt")}, RENAMING), 0, "2 edit(s) across 2 file(s)");
		test.same("both are written", test.read("b.txt") + test.read("c.txt"), "and loadEach there\nx = loadEach\n");
	}

	const testGroup GROUP("edit", {{"a rename in files named without a folder", bareNames},
		{"a rename in files named in two ways", mixedNames}});
}
