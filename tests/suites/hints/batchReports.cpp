// What a batch reports on all its edits together: names left in other files, where edits landed, lines taken along.
#include "batchCalls.h"

#include "regex.h"

namespace {
	using batchCalls::namedFiles;
	using batchCalls::ofFile;
	using batchCalls::ofFolder;
	using batchCalls::report;

	const std::string TIGHT_BRACES = "if(a){\n}\nif(a){\n}\nif(a){\n}\nif(a){\n}\nif(a){\n}\nlast\nend\n";

	void bracesOfWholeBatch(testCase& test) {
		const report shrunk = ofFile(test, TIGHT_BRACES, "@@ replace\nlast\n@@ with\n\twhile(b) {\n\t}\n"
			"@@ replace\nif(a){\n}\nif(a){\n}\nif(a){\n}\nif(a){\n}\nif(a){\n@@ with\nif(c){\n");
		test.check("its line is the one it has after the whole batch, with the line as the file writes it", shrunk.check()
			== "L3 edit #1: it writes ') {' where this file has '){' 5 times and never ') {'; unless the task asks for the"
				" other, write it the file's way: while(b){", shrunk.text());
		test.check("a file with something to check gets no all-clear", !shrunk.written().has("note"), shrunk.text());
		const report two = ofFile(test, TIGHT_BRACES,
			"@@ replace\nlast\n@@ with\nwhile(b) {\n}\n@@ replace\nend\n@@ with\nfor(c) {\n}\n");
		test.check("each edit that breaks the habit is named", two.written()["check"].size() == 2, two.text());
		const report righted = ofFile(test, TIGHT_BRACES,
			"@@ replace\nlast\n@@ with\nwhile(b) {\n}\n@@ replace\nwhile(b) {\n@@ with\nwhile(b){\n");
		test.check("one that a later edit put right is not", !righted.hasCheck(), righted.text());
		const report refused = ofFile(test, TIGHT_BRACES,
			"@@ replace\nlast\n@@ with\nwhile(b) {\n}\n@@ replace\nnowhere\n@@ with\nx\n");
		test.check("a batch refused for an anchor names the brace as well",
			text::contains(refused.refusal(), "anchor not found")
			&& text::contains(refused.refusal(), "\n  #1 besides that: it writes ') {' where this file has"), refused.text());
	}

	void dryRun(testCase& test) {
		const report dry = ofFile(test, TIGHT_BRACES, "@@ replace\nlast\n@@ with\nother\n", {"--dry"});
		const Json& planned = dry.json["would_write"].at(0);
		test.check("a dry run lists what it would write, and calls nothing written or current", planned.isObject()
			&& !dry.json.has("written") && planned["would_change"] == Json(true) && !planned.has("note")
			&& dry.json["dry"] == Json(true), dry.text());
	}

	const std::string OLD_LINE = "old_limit\n";
	const namedFiles RENAMED = {{"one.txt", "limit = old_limit\n"}, {"two.txt", "show(old_limit)\n"},
		{"three.txt", "width = 1\nuse(old_limit)\n"}, {"lib/four.txt", "x\nold_limit\nmy_old_limit\nold_limit + 1\n"},
		{"lib/five.txt", "old_limits\n"}, {"vendor/six.txt", OLD_LINE}, {"seven.bin", std::string("old_limit\0\n", 11)}};
	const std::string RENAME_ONE = "@@ replace in one.txt\nlimit = old_limit\n@@ with\nlimit = new_limit\n";
	const std::string CHANGE_THREE = "@@ replace in three.txt\nwidth = 1\n@@ with\nwidth = 2\n";
	const std::string RENAME_TWICE = RENAME_ONE + "@@ replace in two.txt\nshow(old_limit)\n@@ with\nshow(new_limit)\n"
		+ CHANGE_THREE;

	// A name renamed in some files of a batch and left in others.
	void renamedInSeveralFiles(testCase& test) {
		const Strings edited = {"one.txt", "two.txt", "three.txt"};
		const report renamed = ofFolder(test, RENAMED, edited, RENAME_TWICE);
		test.check("a name renamed in other files of the batch is named where a written file still has it", renamed.check(2)
			== "old_limit, which this batch renames to new_limit in one.txt and two.txt, still stands here on line 2;"
				" if the task means every one, that is still to do", renamed.text());
		test.check("and once for the call in the files it does not write, less vendored and binary ones and longer names",
			renamed.json["check"] == Json::list({"this batch puts new_limit in place of old_limit in several files, and"
				" old_limit also stands in files it does not write: lib/four.txt:2 `old_limit`, lib/four.txt:4 `old_limit"
				" + 1`; look at each line for the renamed one"}), renamed.text());
		namedFiles manyLeft = RENAMED;
		manyLeft["lib/four.txt"] = text::repeat(OLD_LINE, 13);
		const report many = ofFolder(test, manyLeft, edited, RENAME_TWICE);
		test.check("by their numbers alone when the lines are many", text::contains(many.json["check"].at(0).text(),
			"lib/four.txt (lines 1, 2, 3, 4, 5 and 8 more); look"), many.text());
	}

	void renamedInOneFile(testCase& test) {
		const Strings edited = {"one.txt", "three.txt"};
		const std::string oneRename = RENAME_ONE + CHANGE_THREE;
		const report unknown = ofFolder(test, RENAMED, edited, text::replace("show(old_limit)", "nowhere", RENAME_TWICE)
			+ "@@ replace in three.txt\nnowhere\n@@ with\nx\n");
		test.check("a filter for a file not given is refused as before", !unknown.json.has("written"), unknown.text());
		const report renamed = ofFolder(test, RENAMED, edited, oneRename);
		test.check("a name renamed in one file alone is not looked for in the rest", !renamed.json.has("check")
			&& text::contains(renamed.check(1), "new_limit in one.txt, still stands here on line 2;"), renamed.text());
		const report plainWord = ofFolder(test, {{"one.txt", "limit = count\n"}, {"three.txt", "width = 1\nuse(count)\n"}},
			edited, text::replace("new_limit", "total", text::replace("old_limit", "count", oneRename)));
		test.check("nor a plain word of one file taken for the same name in another", !plainWord.hasCheck(1),
			plainWord.text());
		const report refused = ofFolder(test, RENAMED, edited, oneRename + "@@ replace in one.txt\nnowhere\n@@ with\nx\n");
		test.check("nor is one of a file that was refused", refused.json["written"].size() == 1 && !refused.hasCheck(),
			refused.text());
	}

	const std::string TWELVE_DOTS = text::repeat(".\n", 12);

	void landedEdits(testCase& test) {
		const report dry = ofFile(test, TWELVE_DOTS, "@@ replace @3\n.\n@@ with\na\nb\n@@ replace @4\n.\n@@ with\nc\n"
			"@@ replace @9\n.\n@@ with\nd\n@@ delete @11\n.\n", {"--dry"});
		test.check("a dry run too names the lines pinned edits have after the whole batch",
			dry.json["would_write"].at(0)["landed"].text() == "L3-5, L10; cut above L12", dry.text());
		const report every = ofFile(test, "a\nb\na\nc\na\na\n", "@@ replace re all\n^a$\n@@ with\nx\n");
		test.check("so does an edit of every match", every.written()["landed"].text() == "L1, L3, L5-6", every.text());
		const report once = ofFile(test, "a\nb\n", "@@ replace\nb\n@@ with\nx\n");
		test.check("an edit of an anchor that stands once says nothing of it", !once.written().has("landed"), once.text());
	}

	// Every occurrence of a plain anchor, and one of the lines of a pattern.
	void chosenMatches(testCase& test) {
		const report every = ofFile(test, "a b a\nb\na\n", "@@ replace all\na\n@@ with\naa\n");
		test.check("all takes every occurrence of a plain anchor", every.content == "aa b aa\nb\naa\n"
			&& every.written()["edits"] == Json(3), every.text());
		const report hinted = ofFile(test, TWELVE_DOTS, "@@ replace re @5\n^\\.$\n@@ with\nx\n");
		test.check("a hint names one of the lines a pattern matches",
			hinted.content == text::repeat(".\n", 4) + "x\n" + text::repeat(".\n", 7)
				&& hinted.written()["landed"].text() == "L5", hinted.text());
		const report missed = ofFile(test, "a\nb\nb\nb\nb\nb\na\n", "@@ replace re @4\n^a$\n@@ with\nx\n");
		test.check("one that names none of them is refused with the nearest", text::startsWith(missed.refusal(),
			"regex /^a$/ matched 2 lines, but not line @4 itself; the nearest is line 1"), missed.text());
	}

	report patternReport(testCase& test, const std::string& content, const std::string& pattern, const std::string& line) {
		return ofFile(test, content, "@@ replace re\n" + pattern + "\n@@ with\n" + line + "\n");
	}

	// The replacement of a pattern is the whole new line, though the pattern matched a part of it.
	void partlyMatchedLines(testCase& test) {
		const std::string line = "Large box: 40 pieces\n";
		const report part = patternReport(test, line, "40", "50");
		test.check("a replacement for the match alone is refused with what the line would lose",
			text::startsWith(part.refusal(), "regex /40/ matched only '40' of L1, but 'with' is the whole new line, so"
				" 'Large box:' and 'pieces' would be lost.")
				&& part.content == line, part.text());
		const report whole = patternReport(test, line, "40", "Large box: 50 pieces");
		test.check("a whole new line is taken", whole.content == "Large box: 50 pieces\n", whole.text());
		const report covering = patternReport(test, line, "^.*40.*$", "50");
		test.check("so is anything where the pattern covers the line", covering.content == "50\n", covering.text());
	}

	void referencesInReplacements(testCase& test) {
		const report group = patternReport(test, "box 40\n", "^(\\w+) \\d+$", "$1 50");
		test.check("a group reference written as it stands is named with the tool that fills it in",
			text::contains(group.check(), "'$1' was written as it stands, since 'with' is no pattern; ft_replace"),
			group.text());
		const report code = patternReport(test, "box 40\n", "^box.*$", "box\\x{A0}50");
		test.check("and a character code with its JSON form", text::contains(code.check(), R"(write \u00a0 in the JSON)"),
			code.text());
		const report kept = patternReport(test, "cost $1 40\n", "^cost.*$", "cost $1 50");
		test.check("one the line had before is not", !kept.hasCheck(), kept.text());
	}

	// The notes on a delete of this text that say its blank lines went on both sides.
	Strings joinNotes(testCase& test, const std::string& anchor) {
		const report cut = ofFile(test, "one\n\ntwo\n\nthree\n", "@@ delete\n" + anchor + "\n@@\n");
		if(cut.written().isNull()) return {"batch failed: " + cut.text()};
		return regex::kept("~blank lines on both sides~", cut.written()["check"].texts());
	}

	void deletedBlocks(testCase& test) {
		const Strings both = joinNotes(test, "\ntwo\n\n");
		test.check("a delete of a block with both its blank lines names the two lines that now touch", both.size() == 1
			&& text::contains(both[0],
				"edit #1: it took out the blank lines on both sides of the text, so 'one' and 'three' now touch"),
			text::join("\n", both));
		const Strings below = joinNotes(test, "two\n\n");
		test.check("a delete that leaves one blank line gets no such note", below.empty(), text::join("\n", below));
		const Strings last = joinNotes(test, "\nthree\n");
		test.check("nor does one of the last block", last.empty(), text::join("\n", last));
		const report along = ofFile(test, "one\n\ntwo\n\nthree\n", "@@ delete\ntwo\n");
		test.check("a delete that took a blank line along says so beside the all-clear", along.content == "one\n\nthree\n"
			&& text::contains(along.written()["note"].text(),
				"no need to Read it back; edit #1 took the blank line below along"), along.text());
	}

	void unchangedText(testCase& test) {
		const report unchanged = ofFile(test, "one\ntwo\n", "@@ replace\ntwo\n@@ with\ntwo\n");
		test.check("a replacement equal to its anchor is told, without the all-clear", unchanged.written()["check"]
			== Json::list({"L2 edit #1: nothing changed: the replacement is the same text as the anchor"})
			&& !unchanged.written().has("note"), unchanged.text());
	}

	void movedByOneBatch(testCase& test) {
		const std::string move = "@@ replace\ntail\n@@ with\nalpha\ntail\n@@ delete\nalpha\n";
		const report moved = ofFile(test, "head\nalpha\nbeta\ntail\n", move);
		test.check("an anchor an earlier edit wrote once more is the one the file had", moved.content
			== "head\nbeta\nalpha\ntail\n" && text::contains(moved.written()["note"].text(),
				"edit #2: an earlier edit of this call wrote its anchor once more"), moved.text());
		const report twice = ofFile(test, "alpha\nalpha\ntail\n", move);
		test.check("one the file had twice stays ambiguous", text::contains(twice.refusal(), "ambiguous"), twice.text());
	}

	const testGroup GROUP("hints", {{"braces of a whole batch", bracesOfWholeBatch}, {"a dry run", dryRun},
		{"a name renamed in several files", renamedInSeveralFiles}, {"a name renamed in one file", renamedInOneFile},
		{"where edits landed", landedEdits}, {"chosen matches", chosenMatches},
		{"lines matched in part", partlyMatchedLines}, {"references in replacements", referencesInReplacements},
		{"deleted blocks", deletedBlocks}, {"an unchanged text", unchangedText},
		{"a block moved by one batch", movedByOneBatch}});
}
