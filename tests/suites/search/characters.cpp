// Bytes and characters: hex dumps, patterns over UTF-8 with a stray byte, spaces that look like plain ones, escapes,
// whole words and matches in UTF-16 or compressed text.
#include "regex.h"
#include "searchChecks.h"
#include "testArchives.h"

using searchChecks::inUtf16;

namespace {
	// The bytes of the lines asked for.
	void hexDumps(testCase& test) {
		test.write("dump.txt", "first\nsecond\nthird\nlast\n");
		test.same("hex dumps the lines asked for", test.ft({"show", "--hex", "dump.txt", "2", "3"}).lines(),
			Strings{"dump.txt: hex of bytes 7-19 of 24",
				"00000006  73 65 63 6f 6e 64 0a 74  68 69 72 64 0a           |second.third.|"});
		test.answers("the last ones", test.ft({"show", "--hex", "--last", "1", "dump.txt"}), 0, "bytes 20-24 of 24");
		test.answers("those from one text to another",
			test.ft({"show", "--hex", "--from", "second", "--to", "third", "dump.txt"}), 0, "bytes 7-19 of 24");
		test.write("dumpWide.txt", inUtf16("é\nb\nc\n"));
		test.answers("at their place in UTF-16 text", test.ft({"show", "--hex", "dumpWide.txt", "2", "2"}), 0,
			"hex of bytes 7-10 of 14\n00000006  62 00 0a 00");
		test.write("dumpLatin.txt", "a\ncaf\xE9\nb\n");
		test.answers("and in Latin-1 text", test.ft({"show", "--hex", "--around", "café", "dumpLatin.txt"}), 0,
			"63 61 66 e9");
		test.answers("a line past the end has no bytes", test.ft({"show", "--hex", "dump.txt", "9"}), 1,
			"line 9 is outside 1..4");
		for(const Strings& form : std::vector<Strings>{Strings{}, Strings{"--hex"}}) {
			test.answers("an end before the start " + text::join(" ", form),
				test.ft(searchChecks::joined({Strings{"show"}, form, Strings{"dump.txt", "3", "2"}})), 1,
				"end 2 is before start 3");
		}
	}

	// Patterns take whole characters, and a byte that is no part of one as one of its own.
	void wholeCharacters(testCase& test) {
		test.write("towns.txt", "zürich\nbasel\ngenève\néèê\xE9 x\n");
		test.answers("a count of dots counts characters", test.ft({"grep", "^.{6}$", "towns.txt"}), 0, "1:zürich");
		test.answers("in a line with a stray byte too", test.ft({"grep", "^é...\\sx$", "towns.txt"}), 0, "towns.txt");
		test.answers("a pattern that names bytes finds them", test.ft({"grep", "-c", R"([\x80-\xFF])", "towns.txt"}), 0,
			"3 matching lines");
		test.answers("also one alone", test.ft({"grep", R"(\xE9 x)", "towns.txt"}), 0, "1 matching line");
		test.answers("tally counts whole characters", test.ft({"tally", "--pattern", "^gen(.)", "towns.txt"}), 0, "è");
	}

	void lookAlikeSpaces(testCase& test) {
		test.write("blanks.txt", "a\u202Fb\u202Fc\nd\u2009e\u3000f\n" + text::repeat("\u00A0", 9) + "\n");
		test.answers("look-alike spaces are named with each place", test.ft({"show", "blanks.txt"}), 0,
			"hidden characters: U+202F NARROW NO-BREAK SPACE 2 times at 1:2 1:4, U+2009 THIN SPACE at 2:2,"
			" U+3000 IDEOGRAPHIC SPACE at 2:4, U+00A0 NO-BREAK SPACE 9 times, first at 3:1");
	}

	// Characters written as escapes in a literal search.
	void escapesAsWritten(testCase& test) {
		test.write("escapes/note.txt", "strip \\u200b here\n");
		test.write("escapes/text.txt", "one\nzero\u200Bwidth\n");
		test.answers("fixed says where the character named is", test.ft({"grep", "-r", "-F", "\\u200b", "escapes"}), 0,
			"note: fixed reads \\u200b as written; the character it names is on 1 line: escapes/text.txt:2");
		test.answers("and does when the text is nowhere", test.ft({"grep", "-r", "-F", "\\x{200b}", "escapes"}), 2,
			"the character it names is on 1 line: escapes/text.txt:2");
		const programAnswer folder = test.ft({"grep", "-r", "-F", "C:\\temp", "escapes"});
		test.check("a \\t that names nothing is left alone", !text::contains(folder.all(), "fixed reads"), folder.all());
	}

	void wholeWords(testCase& test) {
		test.write("letters.txt", "Straße\ncafé noir\nsay “foo” now\nfoo—bar\n");
		const std::vector<std::pair<std::string, int>> words = {{"Stra", 0}, {"caf", 0}, {"foo", 2},
			{"Straße", 1}, {"café", 1}};
		for(const auto& [word, count] : words) {
			long long found = 0;
			const auto counted = regex::first("~(\\d+) matching~", test.ft({"grep", "-c", "-w", word, "letters.txt"}).all());
			if(counted) found = text::toInteger((*counted)[1]);
			test.same("the word " + word, found, count);
		}
	}

	// Matches beside the search in text that is not plain bytes.
	void matchesOutside(testCase& test) {
		test.makeFolder("project/.git");
		test.write("project/src/a.ts", "needle\n");
		test.write("project/app/packed.log.gz", testArchives::gzip("needle\n"));
		test.write("project/app/notes.md", "nothing\n");
		test.write("project/app/program", std::string("\0\1\nneedle\n", 10));
		test.write("project/app/wide.ts", inUtf16("one\nneedle\n"));
		test.answers("outside the folder searched", test.ft({"grep", "-r", "needle", "project/src"}), 0,
			"2 more matching lines outside project/src, not counted here: app/packed.log.gz:1, app/wide.ts:2;");
		test.answers("and in the files the include left out",
			test.ft({"grep", "-r", "--include", "*.md", "needle", "project/app"}), 2,
			"2 matching lines in files include=\"*.md\" left out: project/app/packed.log.gz:1, project/app/wide.ts:2;");
	}

	const testGroup GROUP("search", {{"hex dumps", hexDumps}, {"patterns take whole characters", wholeCharacters},
		{"look-alike spaces", lookAlikeSpaces}, {"escapes in a literal search", escapesAsWritten},
		{"whole words", wholeWords}, {"matches outside the search", matchesOutside}});
}
