// Why a text to edit is not found: the true difference and its place, in a legacy charset and in a large file too.
#include "editChecks.h"

namespace {
	using namespace editChecks;

	constexpr double MOST_SECONDS = 2;

	std::string missOf(testCase& test, const std::string& content, const std::string& anchor) {
		return runBatch(test, content, {{"replace", anchor}, {"with", "x"}}).errors;
	}

	void legacyCharset(testCase& test) {
		const std::string content = "avril\nao\xFBt septembre\n";
		const programAnswer spaced = runReplace(test, content, {"replace", "août  septembre", "x"});
		test.check("a Latin-1 line is compared as text", spaced.complains("differs from L2 only in whitespace"),
			spaced.errors);
		const programAnswer counted = runReplace(test, content, {"replace", "--expect", "9", "août", "x"});
		test.check("and its matches are named", counted.complains("matches are at line(s) 2"), counted.errors);
		const programAnswer raw = runReplace(test, content, {"replace", "--expect", "9", "ao\xFBt", "x"});
		test.check("those of its own bytes too", raw.complains("matches are at line(s) 2"), raw.errors);
	}

	void letterCase(testCase& test) {
		const std::string both = missOf(test, "\tif (Foo)  Bar baz\n\tsecond\n", "if (foo) Bar baz");
		test.check("a miss by case and whitespace names both and shows the line",
			text::contains(both, "both its case and its whitespace differ") && text::contains(both, "L1:")
				&& text::contains(both, "file:  if (Foo)  Bar baz"), both);
		const std::string alone = missOf(test, "first\nif (Foo) Bar\n\tbaz\n", "if (foo) Bar\n\tbaz");
		test.check("one by case alone shows the line it is in", text::contains(alone,
			"the case differs: L2 has 'if (Foo) Bar' where the anchor has 'if (foo) Bar'."), alone);
	}

	void characters(testCase& test) {
		const std::string accents = missOf(test, "$label = 'ééééé'; $size = 10;\n",
			"$label = 'ééééé'; $size = 12;");
		test.check("the place of the difference counts characters", text::contains(accents,
			"first difference at character 28: '2;' in the anchor, '0;' in the file"), accents);
	}

	void likeLines(testCase& test) {
		const std::string line = "0,0,0\n";
		test.write("like.txt", text::repeat(line, 160000));
		const programAnswer missed = test.ft({"batch", "like.txt"},
			{.input = batchOf({{"replace", text::repeat(line, 2000) + "end"}, {"with", "q"}})});
		test.check("an anchor of like lines is refused with the lines that match", missed.exit == 2
			&& missed.complains("anchor lines 1-2000 match L1-2000"), missed.errors);
		test.inTime("and at once", missed, MOST_SECONDS);
	}

	const testGroup GROUP("edit", {{"a miss in a Latin-1 file", legacyCharset}, {"a miss by case", letterCase},
		{"a miss behind accents", characters}, {"a miss among like lines", likeLines, company::none}});
}
