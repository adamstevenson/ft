// An anchor that misses is told what parts it from the file, and a file that came with its markup escaped is put right.
#include "batchCalls.h"

namespace {
	const std::string FILLER = text::repeat("filler ", 20);

	std::string missReason(testCase& test, const std::string& content, const std::string& anchor,
		const std::string& command = "replace") {
		const batchCalls::report missed = batchCalls::ofFile(test, content,
			"@@ " + command + "\n" + anchor + "\n@@ with\nx\n");
		if(!missed.json.has("failed")) return missed.text();
		return missed.refusal();
	}

	// Characters that look alike, or that are not seen at all.
	void alikeCharacters(testCase& test) {
		const std::string spaces = missReason(test, "one\nLarge box: 10\u00A0" "000 per\u202Fyear\n",
			"Large box: 10 000 per year");
		test.check("a no-break space is named, with the whole text as JSON writes it", text::contains(spaces,
			"the file has U+00A0 NO-BREAK SPACE there where the anchor has a plain space: in the JSON the file's text is "
			R"("Large box: 10\u00a0000 per\u202fyear")"), spaces);
		const std::string inLongLine = missReason(test, FILLER + "(about 43\u202F" "000) " + FILLER + "\n", "43 000)");
		test.check("so is one in a short part of a long line", text::contains(inLongLine,
			"anchor line 1 is L1 but for its spaces; first difference at character 3:")
				&& text::contains(inLongLine, R"JSON(the file's text is "43\u202f000)")JSON"), inLongLine);
		const std::string quote = missReason(test, "one\nit is \u201Cso\u201D\n", "it is \"so\"");
		test.check("and a curly quote", text::contains(quote,
			"U+201C LEFT DOUBLE QUOTATION MARK there where the anchor has a plain quote"), quote);
		const std::string unseen = missReason(test, "one\nfoo\u200B" "bar = 1\n", "foobar = 1");
		test.check("and a sign that is not seen", text::contains(unseen,
			"U+200B ZERO WIDTH SPACE there, which is not seen, and the anchor has not"), unseen);
	}

	void doubledBackslashes(testCase& test) {
		const std::string part = missReason(test, FILLER + R"(match(/\d+\.\w/) )" + FILLER + "\n", R"(\\d+\\.\\w)");
		test.check("an anchor with every backslash doubled is told so", text::contains(part,
			"every backslash of the anchor is doubled: with half of them it is in the file, at L1"), part);
		const std::string hinted = missReason(test, R"(one
match(/\d+\.\w/)
)", R"(match(/\\d+\\.\\w/))", "replace @2");
		test.check("with a hint too", text::contains(hinted, "every backslash of the anchor is doubled"), hinted);
		const std::string row = missReason(test, FILLER + R"(= 'a\\\b' )" + FILLER + "\n", R"(= 'a\\\\b')");
		test.check("a row of backslashes gets both counts", text::contains(row,
			"the file has 3 backslashes there, 6 in the JSON; the anchor has 4"), row);
	}

	void nearestText(testCase& test) {
		const std::string part = missReason(test, FILLER + "colour = bright " + FILLER + "\n", "color = bright");
		test.check("a short anchor is laid beside the part of the line it fits", text::contains(part, "yours: color = bright")
			&& text::contains(part, "first difference at character 5"), part);
	}

	// A hint whose line holds only a part of the anchor.
	void partAtTheHint(testCase& test) {
		const std::string block = "allow a\nallow b\n}\n";
		const std::string gap = text::repeat("x\n", 8);
		const std::string part = missReason(test, "allow a\nallow b\nallow c\nallow d\n}\n" + gap + block + gap + block,
			"allow a\nallow b\n}", "replace @1");
		test.check("what parts the anchor from the text at the hint comes before the nearest full match", text::contains(part,
			"At the hint: anchor lines 1-2 match L1-2; anchor line 3 '}' is L3 'allow c' in the file. If that is the place, "
			"put the anchor right there.")
				&& text::contains(part, "The nearest full match is another place, line 14, 13 lines away"), part);
		const std::string nowhere = missReason(test, text::repeat(block + gap, 3), "allow a\nallow c\n}", "replace @23");
		test.check("an anchor that is nowhere is compared with the text at the hint", text::contains(nowhere,
			"anchor line 1 matches L23; anchor line 2 'allow c' is L24 'allow b'"), nowhere);
	}

	void escapedMarkup(testCase& test) {
		const programAnswer script = test.ft({"write", "a.php"},
			{.input = "&lt;?php\nif($a &gt; 1 && $b) $c-&gt;run('&amp;');\n"});
		test.check("every < and > escaped is written as the sign, an &amp; beside bare ones as it is", test.read("a.php")
			== "<?php\nif($a > 1 && $b) $c->run('&amp;');\n"
			&& text::contains(script.all(), "was written with the signs themselves"), script.all());
		test.ft({"write", "a.html"},
			{.input = "&lt;!DOCTYPE html&gt;\n&lt;p title=&quot;x&quot;&gt;a &amp;amp; b&lt;/p&gt;\n"});
		test.same("ampersands escaped as well come back too", test.read("a.html"),
			"<!DOCTYPE html>\n<p title=\"x\">a &amp; b</p>\n");
		const std::string mixed = "&lt;!DOCTYPE html&gt;\n<p>&lt;b&gt;</p>\n";
		const programAnswer kept = test.ft({"write", "--allow-invalid", "b.html"}, {.input = mixed});
		test.check("a file with bare ones is written as given", test.read("b.html") == mixed, kept.all());
	}

	const testGroup GROUP("hints", {{"characters that look alike", alikeCharacters},
		{"an anchor with doubled backslashes", doubledBackslashes}, {"the nearest text", nearestText},
		{"a part of the anchor at the hint", partAtTheHint}, {"escaped markup", escapedMarkup}});
}
