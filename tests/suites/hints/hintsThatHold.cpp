// What a search says beside its matches holds: a hint never ends the search, takes no other name for the one sought, says
// how far it looked, and names a pattern that finds what it says.
#include "regex.h"
#include "testCase.h"

namespace {
	const std::string LINE_ENDS = "keeps apart from the text";

	// A set of characters all but some is no part of what a pattern needs, its quantifier neither.
	void setsWithQuantifiers(testCase& test) {
		test.write("words.txt", "one two\nthree four\n");
		for(const std::string pattern : {"([^x]+)zzz", "[^ ]+ zzz", "[^x]{2,}zzz", "a[^x]*?zzz"}) {
			test.answers(pattern + " finds nothing and is no bad pattern", test.ft({"grep", pattern, "words.txt"}), 2,
				"no match for " + pattern + " in words.txt");
		}
		test.answers("nor does it end the search for the pattern beside it",
			test.ft({"grep", "--queries", "words.txt"}, {.input = "([^x]+)zzz\nthree\n"}), 0, "2:three four");
		test.answers("a match over lines is shown", test.ft({"grep", "--multiline", "([^x]+)four", "words.txt"}), 0,
			"1:one two\n2-three four");
		test.answers("and none over lines is said", test.ft({"grep", "--multiline", "[^ ]+ zzz", "words.txt"}), 2,
			"no match for [^ ]+ zzz (multiline)");
	}

	void escapesBesideCarriageReturns(testCase& test) {
		test.write("crlf.txt", "one\r\ntwo\r\n");
		for(const std::string pattern : {R"(dir\\r?un)", R"(dir\\r*)", R"([^x]+\r?zzz)", R"(\x0[^a]dzzz)"}) {
			const programAnswer unasked = test.ft({"grep", pattern, "crlf.txt"});
			test.check(pattern + " needs no \\r", unasked.exit == 2 && !text::contains(unasked.all(), LINE_ENDS), unasked.all());
		}
		for(const std::string pattern : {R"(\[^\r])", R"([^x]+\r$)", R"(dir\\\r)"}) {
			test.answers(pattern + " needs one", test.ft({"grep", pattern, "crlf.txt"}), 2, LINE_ENDS);
		}
	}

	// A keyword is read in any case, a name only as it is written.
	void namesInAnotherCase(testCase& test) {
		test.write("src/User.php", "<?php\nclass User {}\n");
		test.write("src/session.php", "<?php\nfunction user(): User { return new User(); }\n");
		test.write("src/names.ts", "import { user as account, User } from './a';\n"
			"import { person as user, User as Member } from './b';\n");
		const programAnswer found = test.ft({"grep", "-r", "User", "src"});
		test.check("function user() declares no User", found.exit == 0 && !found.says("lines declare User"), found.all());
		test.check("user as account gives User no other name", !found.says("user as account\""), found.all());
		test.check("person as user gives nothing the name User", !found.says("the name User"), found.all());
		test.check("User as Member does give it one", found.says("names.ts:2 \"User as Member\""), found.all());
		test.write("src/older.php", "<?php\nCLASS User {}\n");
		test.answers("a keyword in capitals declares", test.ft({"grep", "-r", "User", "src"}), 0, "2 lines declare User: ");
	}

	void filesLookedAt(testCase& test) {
		const std::string content = "<?php\nuse App\\Source as Contract;\nclass Source {}\n";
		for(int number = 0; number < 2003; number++) test.write(text::format("many/%04d.php", number), content);
		const programAnswer many = test.ft({"grep", "-r", "Source", "many"});
		const std::string part = "in the first 2000 of 2003 files ";
		test.answers("the declarations are those of the files looked at", many, 0,
			"note: Source: " + part + "2000 lines declare Source: ");
		test.answers("so are the other names", many, 0, "note: " + part + "2000 lines give Source another name: ");
		test.write("few/one.php", content);
		test.write("few/two.php", content);
		const programAnswer few = test.ft({"grep", "-r", "Source", "few"});
		test.answers("where every file is looked at nothing is said of it", few, 0, "note: Source: 2 lines declare Source: ");
		test.check("for the other names neither", few.says("note: 2 lines give Source") && !few.says("in the first"),
			few.all());
	}

	// Counts with the literal, takes the pattern the verdict names, and counts with that.
	void offeredPattern(testCase& test, const std::string& literal, const std::string& longer, const std::string& offered) {
		const std::string line = "run " + literal + " now\n";
		test.write("calls.log", line + line + line + "run " + longer + " now\n");
		const programAnswer counted = test.ft({"tally", "--pattern", literal, "calls.log"});
		test.answers("a longer word is named beside " + literal, counted, 0, "1 of 4 matches is inside a longer word (" + longer);
		const std::optional<regex::match> named = regex::first("~pattern=\"([^\"]+)\" keeps whole words only~", counted.verdict());
		if(!named) test.stop("no pattern is named: " + counted.all());
		test.same("the pattern named for " + literal, (*named)[1], offered);
		const programAnswer whole = test.ft({"grep", "-c", "--", (*named)[1], "calls.log"});
		test.answers("it finds the whole words alone", whole, 0, "3 matching lines");
	}

	void patternsForWholeWords(testCase& test) {
		offeredPattern(test, "--no-tag", "--no-tags", R"((?<!\w)--no-tag\b)");
		offeredPattern(test, "--no-tag", "x--no-tag", R"((?<!\w)--no-tag\b)");
		offeredPattern(test, "tmp-", "tmp-9", R"(\btmp-(?!\w))");
		offeredPattern(test, "req-7f3a91", "req-7f3a91b", R"(\breq-7f3a91\b)");
	}

	const testGroup GROUP("hints", {{"sets of characters with a quantifier", setsWithQuantifiers},
		{"escapes beside carriage returns", escapesBesideCarriageReturns}, {"names in another case", namesInAnotherCase},
		{"files looked at for names", filesLookedAt}, {"patterns for whole words", patternsForWholeWords}});
}
