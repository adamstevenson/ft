// The checks of a batch are of the file as it is written, not as it was between two edits.
#include "editChecks.h"

namespace {
	using namespace editChecks;

	std::string notesOf(testCase& test, const std::string& content, const editChecks::sections& commands) {
		const programAnswer answer = runBatch(test, content, commands);
		if(answer.exit != 0) test.stop(answer.all());
		return text::join("\n", answer.notes());
	}

	void putRight(testCase& test) {
		test.same("a blank line that a later edit writes is not missed",
			notesOf(test, "alpha one\n\nbeta two\n\ngamma three\n", {{"replace", "alpha one\n"},
				{"with", "alpha uno"}, {"replace", "beta two"}, {"with", "\nbeta dos"}}), "");
		test.same("nor a backslash that is back", notesOf(test, "pattern = a\\/b\n",
			{{"replace", "pattern = a\\/b"}, {"with", "pattern = a/b"}, {"replace", "pattern = a/b"},
				{"with", "pattern = a\\/b"}}), "");
		test.same("a line that is not empty any more is not called so", notesOf(test, "key = old value\nother = 1\n",
			{{"replace re", "^.*key.*$"}, {"with", ""}, {"replace", "\nother"}, {"with", "other"}}), "");
	}

	void stillWrong(testCase& test) {
		const std::string blank = notesOf(test, "alpha one\n\nbeta two\n\ngamma three\n",
			{{"replace", "alpha one\n"}, {"with", "alpha uno"}, {"replace", "beta two"}, {"with", "beta dos"}});
		test.check("a blank line still missing is told, with the lines as they are now",
			text::contains(blank, "it took out the blank line between 'alpha uno' and 'beta dos'"), blank);
		const std::string slash = notesOf(test, "pattern = a\\/b\nnext = 1\n",
			{{"replace", "pattern = a\\/b"}, {"with", "pattern = a/b"}, {"replace", "next = 1"}, {"with", "next = 2"}});
		test.check("so is a lost backslash beside a later edit", text::contains(slash, "lost a backslash"), slash);
		const std::string empty = notesOf(test, "key = old value\nother = 1\n",
			{{"replace re", "^.*key.*$"}, {"with", ""}, {"replace", "other = 1"}, {"with", "other = 2"}});
		test.check("and an emptied line",
			text::contains(empty, "it left this line empty, where 'key = old value' stood"), empty);
	}

	void keptIndentation(testCase& test) {
		const std::string open = "function f() {\n\tif(a) {\n\t\tif(b) {\n\t\t\tg();\n\t\t}\n\treturn 1;\n}\n";
		test.same("a brace added below the anchor's own line lost no indentation",
			notesOf(test, open, {{"replace @5", "}"}, {"with", "}\n\t}"}}), "");
		const std::string pushed = notesOf(test, "\t\t$margin = 1;\n",
			{{"replace", "$margin"}, {"with", "$marginTop = 1;\n\t$margin"}});
		test.check("an anchor pushed down behind a longer name did",
			text::contains(pushed, "'$margin' had 2 characters of indentation and now has 1"), pushed);
		const std::string branch = notesOf(test, "\t\tif(b) {\n\t\t\tg();\n\t\t}\n", {{"replace", "}"},
			{"with", "} else {\n\t\t\th();\n\t}"}});
		test.check("so did a brace that another line now follows",
			text::contains(branch, "'}' had 2 characters of indentation and now has 1"), branch);
	}

	const testGroup GROUP("edit", {{"slips that a later edit put right", putRight},
		{"slips that are still there", stillWrong}, {"a line that stays above what is added", keptIndentation}});
}
