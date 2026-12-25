// What ft batch says of a replacement that did more than its writer may have meant: a slip in blank lines, indentation,
// braces or backslashes, a line left empty, a name left elsewhere.
#include "batchCalls.h"

namespace {
	using batchCalls::replaceNotes;

	bool isOneNote(const Strings& notes, const Strings& allOf) {
		if(notes.size() != 1) return false;
		for(const std::string& words : allOf) {
			if(!text::contains(notes[0], words)) return false;
		}
		return true;
	}

	void noNotes(testCase& test, const std::string& label, const Strings& notes) {
		test.check(label, notes.empty(), text::join("\n", notes));
	}

	void oneNote(testCase& test, const std::string& label, const Strings& notes, const Strings& allOf = {}) {
		test.check(label, isOneNote(notes, allOf), text::join("\n", notes));
	}

	void doubledBlankLines(testCase& test) {
		const std::string words = "two blank lines";
		const std::string two = "one\n\ntwo\n";
		const std::string three = "one\n\ntwo\n\nthree\n";
		oneNote(test, "a replacement ending with a blank line above another names the line over the two",
			replaceNotes(test, two, "one\n", "one\nadded\n\n", words),
			{"edit #1: it leaves two blank lines in a row after 'added', in a file that had none",
				"ends with a blank line and one already followed the anchor"});
		oneNote(test, "a replacement starting with a blank line below another says so",
			replaceNotes(test, two, "two", "\nadded\ntwo", words),
			{"in a row after 'one'", "already stood above the anchor"});
		oneNote(test, "a block replaced by blank lines only, beside another, names the line above",
			replaceNotes(test, three, "\n\ntwo", "\n", words),
			{"in a row after 'one'", "is only blank lines and one already stood beside the anchor"});
		noNotes(test, "one that leaves a single blank line gets no such note",
			replaceNotes(test, three, "\n\ntwo\n\n", "\n\n", words));
		noNotes(test, "an edit that keeps single blank lines gets no such note",
			replaceNotes(test, two, "one", "one\n\nadded", words));
		noNotes(test, "two blank lines are no slip in a file that has them elsewhere",
			replaceNotes(test, "zero\n\n\none\n\ntwo\n", "one\n", "one\nadded\n\n", words));
		noNotes(test, "two blank lines typed inside a replacement are meant",
			replaceNotes(test, two, "one", "one\n\n\nadded", words));
		oneNote(test, "two blank lines are named in a file with hardly any other pair",
			replaceNotes(test, text::repeat("a\n\nb\n\n", 8) + "c\n\n\nd\n\nlast\n", "d\n", "d\nadded\n\n", words),
			{"in a file that nearly everywhere has one"});
	}

	// A replacement that takes out the blank line between two blocks.
	void lostBlankLines(testCase& test) {
		const std::string words = "took out the blank line";
		const std::string blocks = "const A = 1;\n\nfunction b() {\n}\n";
		oneNote(test, "a blank line the replacement leaves out is named with the two lines that now touch",
			replaceNotes(test, blocks, "const A = 1;\n\n", "const A = 2;\n", words),
			{"it took out the blank line between 'const A = 2;' and 'function b() {'"});
		oneNote(test, "so is one above the replaced text",
			replaceNotes(test, blocks, "\nfunction b() {", "function c() {", words));
		noNotes(test, "one that the replacement has further up is not",
			replaceNotes(test, blocks, "const A = 1;\n\n", "const A = 1;\n\n// what it is for\n", words));
	}

	// An edit that takes the indentation of a line from the anchor, which stood behind it.
	void indentationOfPushedLines(testCase& test) {
		const std::string words = "of indentation";
		const std::string content = "open\n\t\t\tkept = 1\n\t\t\tnext = 2\nclose\n";
		oneNote(test, "a line pushed down with less indentation than it had is named with both counts",
			replaceNotes(test, content, "kept", "added = 0\n\t\tkept", words),
			{"edit #1: the line 'kept' had 3 characters of indentation and now has 2:"});
		noNotes(test, "a line pushed down with its own indentation gets no such note",
			replaceNotes(test, content, "kept", "added = 0\n\t\t\tkept", words));
		noNotes(test, "nor does one wrapped a level deeper",
			replaceNotes(test, content, "kept", "if so\n\t\t\t\tkept", words));
		noNotes(test, "nor one whose anchor held its indentation",
			replaceNotes(test, content, "\t\t\tkept", "added\n\t\tkept", words));
	}

	const std::string DEEP_LINE = "open\n\t\t\tkept = 1\nclose\n";

	// An anchor that starts inside the indentation of its line, replaced by a text with another indentation.
	void partOfIndentation(testCase& test) {
		const std::string words = "began inside the indentation";
		oneNote(test, "a line that got deeper than typed is named with its counts",
			replaceNotes(test, DEEP_LINE, "\t\tkept = 1", "\t\t\tkept = 2", words),
			{"edit #1: the anchor began inside the indentation of 'kept = 1': the line had 3 characters of it, the anchor held"
				" only 2, and with the replacement's 3 the line now has 4;"});
		oneNote(test, "so is one whose anchor held none of it",
			replaceNotes(test, DEEP_LINE, "kept = 1", "\t\t\tkept = 2", words));
		noNotes(test, "the same part of the indentation on both sides keeps the line as it was",
			replaceNotes(test, DEEP_LINE, "\t\tkept = 1", "\t\tkept = 2", words));
		noNotes(test, "an anchor with all of it may be indented anew",
			replaceNotes(test, DEEP_LINE, "\t\t\tkept = 1", "\tkept = 2", words));
		noNotes(test, "and one from the middle of the line has none",
			replaceNotes(test, DEEP_LINE, "= 1", "\t= 2", words));
	}

	programAnswer editOfDeepLine(testCase& test, const std::string& anchor, const std::string& replacement) {
		test.write("deep.txt", DEEP_LINE);
		return test.ft({"batch", "deep.txt"}, {.input = "@@ replace\n" + anchor + "\n@@ with\n" + replacement + "\n"});
	}

	void linesAddedToDeepLine(testCase& test) {
		const programAnswer refused = editOfDeepLine(test, "\t\tkept = 1", "\t\tloop {\n\t\t\tkept = 1\n\t\t}");
		test.check("lines added below it, counted from the part the anchor gave, refuse the edit", refused.exit == 2
			&& test.read("deep.txt") == DEEP_LINE && refused.complains(
				"the anchor gives 2 characters of indentation where the line 'kept = 1' has 3, and the replacement adds lines "
				"further out than that line ('}' with 2). Give the anchor"), refused.errors);
		const programAnswer deep = editOfDeepLine(test, "\t\tkept = 1", "\t\tkept = 1\n\t\t\tadded");
		test.check("lines added at the depth of the line in the file go in",
			test.read("deep.txt") == "open\n\t\t\tkept = 1\n\t\t\tadded\nclose\n", deep.errors);
		const programAnswer shallow = editOfDeepLine(test, "kept = 1", "kept = 1\n\t\tadded");
		test.check("so do any below an anchor with none of the indentation",
			test.read("deep.txt") == "open\n\t\t\tkept = 1\n\t\tadded\nclose\n", shallow.errors);
	}

	// A kept line typed again with a space more or less.
	void straySpaces(testCase& test) {
		const std::string words = "one space off";
		const std::string content = "open\n        \tkept = 1\n        \tnext = 2\nclose\n";
		oneNote(test, "a kept line with one space fewer is named with both counts",
			replaceNotes(test, content, "        \tkept = 1", "added = 0\n       \tkept = 1", words),
			{"edit #1: 'kept = 1' had 9 characters of indentation and is written with 8, one space off"});
		oneNote(test, "and one with one space more",
			replaceNotes(test, content, "        \tkept = 1", "         \tkept = 1\nadded", words));
		noNotes(test, "a kept line as it was gets no such note",
			replaceNotes(test, content, "        \tkept = 1", "added\n        \tkept = 1", words));
		noNotes(test, "nor does one a tab deeper",
			replaceNotes(test, content, "        \tkept = 1", "        \t\tkept = 1", words));
		noNotes(test, "nor do several moved alike", replaceNotes(test, content, "        \tkept = 1\n        \tnext = 2",
			"       \tkept = 1\n       \tnext = 2", words));
		noNotes(test, "nor one whose anchor began after the indentation",
			replaceNotes(test, content, "kept = 1", " kept = 1", words));
	}

	Strings braceNotes(testCase& test, const std::string& usual, const std::string& written) {
		return replaceNotes(test, text::repeat("if(a" + usual + "\n}\n", 5) + "last\n", "last", "while(b" + written + "\n}",
			"where this file has");
	}

	// An edit that spaces its braces unlike the file.
	void braces(testCase& test) {
		oneNote(test, "a brace set off by a space in a file that never does so is named with the count",
			braceNotes(test, "){", ") {"), {"it writes ') {' where this file has '){' 5 times and never ') {'"});
		oneNote(test, "and a brace set close in a file that never does so", braceNotes(test, ") {", "){"));
		noNotes(test, "a brace written the file's way gets no such note", braceNotes(test, "){", "){"));
	}

	Strings escapeNotes(testCase& test, const std::string& content, const std::string& written) {
		return replaceNotes(test, content + "last\n", "last", written, "where this file has");
	}

	// An edit that doubles the backslash the file writes once.
	void doubledEscapes(testCase& test) {
		oneNote(test, "an escape with two backslashes in a file that writes it with one is named",
			escapeNotes(test, R"(home = '\~/a')" "\n", R"(more = '\\~/b')"),
			{R"(it writes '\\~' where this file has '\~' once and never '\\~')"});
		noNotes(test, "one written as the file does is not",
			escapeNotes(test, R"(home = '\~/a')" "\n", R"(more = '\~/b')"));
		noNotes(test, "nor one the file has both ways", escapeNotes(test, R"(a = '\~' b = '\\~')" "\n", R"(more = '\\~')"));
		noNotes(test, "nor two backslashes before a letter or a quote, which mean more than one thing",
			escapeNotes(test, R"(a = '\n' b = 'it\'s')" "\n", R"(more = 'App\\' . '\\n')"));
	}

	void lostBackslash(testCase& test) {
		const std::string content = "a = /x\\/y/;\n";
		oneNote(test, "a slash that had a backslash before it is named",
			replaceNotes(test, content, "/x\\/y/", "/z/y/", "lost a backslash"));
		noNotes(test, "one that keeps it is not", replaceNotes(test, content, "/x\\/y/", "/z\\/y/", "lost a backslash"));
	}

	// Everything said of a pattern's edit of these lines.
	std::string patternNotes(testCase& test, const std::string& command, const std::string& replacement) {
		test.write("lines.txt", "one\ntwo\nthree\ntwo\n");
		const programAnswer edited = test.ft({"batch", "lines.txt"},
			{.input = "@@ft-empty-0123abcd@@ " + command + "\n@@ft-empty-0123abcd@@ with\n" + replacement + "\n"});
		return text::join("\n", edited.notes());
	}

	void emptiedLines(testCase& test) {
		noNotes(test, "a text replaced by nothing leaves no line behind and gets no such note",
			replaceNotes(test, "one\ntwo\nthree\n", "two", "", "left this line empty"));
		const std::string single = patternNotes(test, "replace re\n^o.*", "");
		test.check("a pattern replaced by nothing names the line left empty and what stood there", text::contains(single,
			"L1 edit #1: it left this line empty, where 'one' stood; op=delete takes the line out"), single);
		const std::string several = patternNotes(test, "replace re all\n^tw.*", "");
		test.check("and counts the others", text::contains(several,
			"L2 edit #1: it left this line empty, where 'two' stood, and 1 other line as well;"), several);
		test.same("one replaced by text gets no such note", patternNotes(test, "replace re\n^o.*", "uno"), "");
	}

	// A name replaced on one line and left on another.
	void namesLeft(testCase& test) {
		const std::string words = "still stands on";
		const std::string twoCalls = "a = load_hash(1)\nb = 2\nc = load_hash(3)\n";
		const std::string first = "a = load_hash(1)";
		const std::string renamed = "a = load_request(1)";
		oneNote(test, "a name replaced in one call and left in another is named with its line",
			replaceNotes(test, twoCalls, first, renamed, words),
			{"edit #1 put load_request in place of load_hash, which still stands on line 3; if the task means every one"});
		noNotes(test, "one replaced everywhere gets no such note", replaceNotes(test, first + "\n", first, renamed, words));
		noNotes(test, "nor does an edit that changes more than the name",
			replaceNotes(test, twoCalls, first, "a = load_request(9)", words));
		noNotes(test, "nor one whose old name is only part of a longer one",
			replaceNotes(test, first + "\nc = load_hashes(3)\n", first, renamed, words));
		noNotes(test, "nor a name used all over the file",
			replaceNotes(test, first + "\n" + text::repeat("load_hash()\n", 9), first, renamed, words));
	}

	// What was said of a batch of two replaces, or why it was refused.
	std::string tradeNotes(testCase& test, const std::string& content, const std::string& payload) {
		test.write("trade.txt", content);
		const programAnswer edited = test.ft({"batch", "trade.txt"},
			{.input = text::replace("@@", "@@ft-trade-0123abcd@@", payload)});
		if(edited.exit != 0) return edited.errors;
		return text::join("\n", edited.notes());
	}

	void namesTraded(testCase& test) {
		test.same("names that trade places are no rename", tradeNotes(test, "a = left\nb = right\nc = left\n",
			"@@ replace\na = left\n@@ with\na = right\n@@ replace\nb = right\n@@ with\nb = left\n"), "");
		test.same("a line the batch wrote with the old name in it is not listed", tradeNotes(test, "a = left\nb = left + 1\n",
			"@@ replace\na = left\n@@ with\na = west\n@@ replace\nb = left + 1\n@@ with\nb = left + 2\n"), "");
	}

	const testGroup GROUP("hints", {{"doubled blank lines", doubledBlankLines}, {"lost blank lines", lostBlankLines},
		{"indentation of pushed lines", indentationOfPushedLines}, {"a part of the indentation", partOfIndentation},
		{"lines added to a deep line", linesAddedToDeepLine}, {"stray spaces", straySpaces}, {"braces", braces},
		{"doubled escapes", doubledEscapes}, {"a lost backslash", lostBackslash}, {"emptied lines", emptiedLines},
		{"names left on other lines", namesLeft}, {"names traded", namesTraded}});
}
