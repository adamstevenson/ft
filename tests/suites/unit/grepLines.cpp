// ft grep in files that are named: what it prints of the lines that match, and what it says when none does.
#include "answerWords.h"
#include "regex.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	void writeNeedles(testCase& test) {
		test.write("g1.txt", "alpha\nneedle here\nomega\n");
		test.write("g2.txt", "no match\nneedle again\n");
	}

	void matches(testCase& test) {
		writeNeedles(test);
		const programAnswer found = test.ft({"grep", "needle", "g1.txt", "g2.txt"});
		test.check("grep prints file:line:content", hasAll(found.output, {"g1.txt:2:needle here", "g2.txt:2:needle again"}),
			found.all());
		test.same("grep exits 0 on match", found.exit, 0);
		test.same("grep with no match exits 2", test.ft({"grep", "absent", "g1.txt"}).exit, 2);
		const programAnswer folded = test.ft({"grep", "-i", "NEEDLE", "g1.txt"});
		test.check("grep -i is case-insensitive", folded.says("needle here"), folded.all());

		test.write("lit.txt", "call foo(x).bar\n");
		const programAnswer literal = test.ft({"grep", "-F", "foo(x).bar", "lit.txt"});
		test.check("grep -F treats the pattern literally", literal.exit == 0 && literal.says("call foo"), literal.all());
		test.write("i3.txt", "needle here\n");
		const programAnswer numbered = test.ft({"grep", "-n", "needle", "i3.txt"});
		test.check("I: grep -n is accepted", numbered.exit == 0 && numbered.says("\n1:"), numbered.all());

		test.write("gv.txt", "keep one\ndrop two\nkeep three\n");
		const programAnswer inverted = test.ft({"grep", "-v", "drop", "gv.txt"});
		test.check("grep -v prints the lines that do not match", hasAll(inverted.output, {"keep one", "keep three"})
			&& !inverted.says("drop two"), inverted.all());
		const programAnswer only = test.ft({"grep", "-o", "k\\w+", "gv.txt"});
		test.check("grep -o prints only the matched text", only.says("\n1:keep\n") && !only.says("keep one"), only.all());
		const programAnswer names = test.ft({"grep", "-l", "keep", "gv.txt", "g1.txt"});
		test.check("grep -l prints only the names of files that match", names.rows() == "gv.txt\n", names.all());
	}

	void accents(testCase& test) {
		test.write("accents.csv", "id,name\n1,\xC9mile\n2,Ren\xE9\n3,Bob\n");
		const programAnswer folded = test.ft({"grep", "-c", "-i", "é", "accents.csv"});
		test.check("grep -i folds the case of letters outside ASCII, in a decoded file too", folded.says("2 matching lines"),
			folded.all());
		const programAnswer exact = test.ft({"grep", "-c", "é", "accents.csv"});
		test.check("grep without -i keeps é and É apart", exact.says("1 matching line"), exact.all());

		test.write("accents2.txt", "René\nNoël\nHélène\nAgnès\nBob\n");
		const programAnswer one = test.ft({"grep", "-c", "[é]", "accents2.txt"});
		test.check("a class holding é takes é alone, not the letters that share its first byte (ë, è)",
			one.says("2 matching lines"), one.all());
		const programAnswer negated = test.ft({"grep", "-c", "^[^ë]+$", "accents2.txt"});
		test.check("a negated class holding ë leaves out only the lines with ë",
			negated.says("4 matching lines"), negated.all());
		const programAnswer rows = test.ft({"table", "--where", "accents.csv"}, {.input = "name~[é]\n"});
		test.check("table where a column matches a class holding é counts the rows holding é alone",
			rows.says("1 of 3 rows match"), rows.all());
	}

	// PCRE compiles a code point above \xFF only in its UTF-8 mode.
	void codePoints(testCase& test) {
		test.write("zerowidth.txt", "plain line\nzero\u200Bwidth\n");
		const programAnswer found = test.ft({"grep", "\\x{200B}", "zerowidth.txt"});
		test.check("grep compiles a pattern needing UTF-8 mode in it", found.exit == 0 && found.says("\n2:zero\u200Bwidth")
			&& !found.says("plain"), found.all());
		const programAnswer bad = test.ft({"grep", "\\x{200B}(", "zerowidth.txt"});
		test.check("grep still refuses a pattern that compiles in no mode", bad.exit == 1 && bad.complains("bad pattern"),
			bad.all());
	}

	void checkSilent(testCase& test, const std::string& label, const Strings& arguments, int exit) {
		const programAnswer answer = test.ft(arguments);
		test.check(label, answer.exit == exit && text::trim(answer.errors).empty(), answer.all());
	}

	void hintsOnMisses(testCase& test) {
		writeNeedles(test);
		test.write("lit.txt", "call foo(x).bar\n");
		const programAnswer basic = test.ft({"grep", "needle\\|omega", "g1.txt"});
		test.check("a basic-regex alternation that finds nothing explains PCRE in its one sentence", basic.exit == 2
			&& regex::matches(R"(~^[^\n]*PCRE[^\n]*\nfirst lines of ~)", basic.output) && basic.says("a|b"), basic.all());
		checkSilent(test, "a plain miss stays silent", {"grep", "absent", "g1.txt"}, 2);
		checkSilent(test, "an escaped paren that matches gives no hint", {"grep", "foo\\(x", "lit.txt"}, 0);
		checkSilent(test, "an escaped paren that misses gives no hint either: in PCRE it is a correct literal paren",
			{"grep", "absent\\(", "lit.txt"}, 2);
		const programAnswer fixed = test.ft({"grep", "-F", "foo\\(x", "lit.txt"});
		test.check("a fixed search with a regex escape that finds nothing says fixed text is read as written", fixed.exit == 2
			&& hasAll(fixed.output, {"as written", "foo(x"}), fixed.all());
		checkSilent(test, "a plain fixed miss stays silent", {"grep", "-F", "absent", "lit.txt"}, 2);
		const programAnswer several = test.ft({"grep", "--queries", "g1.txt"}, {.input = "needle\nalpha\\|omega\n"});
		test.check("under --queries only the pattern that missed is explained, in a note", several.exit == 0
			&& regex::matches(R"(~^note: .*alpha\\\|omega~m)", several.output) && !several.says("in needle"), several.all());
	}

	void counts(testCase& test) {
		writeNeedles(test);
		const programAnswer both = test.ft({"grep", "-c", "needle", "g1.txt", "g2.txt"});
		test.check("grep -c prints per-file counts spelled out, not as a line number",
			hasAll(both.output, {"g1.txt: 1 matching line", "g2.txt: 1 matching line"}) && !both.says("g1.txt:1"), both.all());
		const programAnswer inverted = test.ft({"grep", "-c", "-v", "needle", "g1.txt"});
		test.check("an inverted grep -c counts the lines not matching", inverted.exit == 0
			&& regex::matches(R"(~g1\.txt: \d+ lines? not matching~)", inverted.output), inverted.all());
		test.write("g3.txt", "nothing here\n");
		const programAnswer three = test.ft({"grep", "-c", "needle", "g1.txt", "g2.txt", "g3.txt"});
		test.check("grep -c omits files with no match", three.says("g1.txt: 1 matching line") && !three.says("g3.txt"),
			three.all());
		const programAnswer limited = test.ft({"grep", "-c", "--limit", "1", "needle", "g1.txt", "g2.txt"});
		test.check("grep -c honours --limit and says how to page",
			hasAll(limited.output, {"g1.txt: 1 matching line", "offset=1"}) && !limited.says("g2.txt"), limited.all());
	}

	void contextLines(testCase& test) {
		test.write("ctx.txt", "a\nmatch\nb\nc\n");
		const programAnswer answer = test.ft({"grep", "-C", "1", "match", "ctx.txt"});
		test.check("grep -C shows context with - markers", answer.says("\n1-a\n2:match\n3-b\n"), answer.all());
		test.check("grep -C stops at the context edge", !answer.says("\n4-c"), answer.all());
	}

	// Which printed lines can be pasted as anchors of an edit, and several patterns in one call.
	void anchors(testCase& test) {
		test.write("tag.php", "\tf() {\n\t\tx;\n\t}\n\tg() {\n\t\tx;\n\t}\n");
		const programAnswer tagged = test.ft({"grep", "--tag", "f\\(\\)|x;", "tag.php"});
		test.check("grep --tag leaves a unique line untagged and pins a repeated one", hasAll(tagged.output,
			{"f() {\n", "x;  [2x pin @"}), tagged.all());

		test.write("anc.php", "class C {\n\tfunction a() {\n\t\treturn 1;\n\t}\n\tfunction b() {\n\t\treturn 1;\n\t}\n}\n");
		const programAnswer unique = test.ft({"grep", "function", "anc.php"});
		test.check("grep prints a unique line untagged, ready to paste as an anchor", unique.exit == 0
			&& unique.says("\n2:\tfunction a() {\n") && !unique.says("[unique]"), unique.all());
		const programAnswer repeated = test.ft({"grep", "return 1;", "anc.php"});
		test.check("grep flags a repeated line to pin with @", repeated.says("[2x pin @3]"), repeated.all());
		// The PHP suite has this label twice, for two files.
		test.same("grep with no match exits 2", test.ft({"grep", "zzzznomatch", "anc.php"}).exit, 2);
		const programAnswer many = test.ft({"grep", "--queries", "-C", "1", "anc.php"},
			{.input = "function a\nfunction b\n"});
		test.check("grep --queries resolves many patterns in one call with context", many.exit == 0
			&& hasAll(many.output, {"# function a", "function a()", "function b()"}), many.all());

		test.write("mfa.php", "<?php\nconst A = 1;\nfoo();\n");
		test.write("mfb.php", "<?php\nconst A = 2;\nbar();\n");
		const programAnswer files = test.ft({"grep", "--queries", "mfa.php", "mfb.php"}, {.input = "const A\n"});
		test.check("grep --queries spans several files", files.exit == 0 && hasAll(files.output, {"mfa.php", "mfb.php"})
			&& text::countOf(files.output, "const A = ") == 2, files.all());
	}

	const testGroup GROUP("unit", {{"grep", matches}, {"grep of accented letters", accents},
		{"grep of code points", codePoints}, {"grep hints on a miss", hintsOnMisses}, {"grep counts", counts},
		{"grep context", contextLines},
		{"grep for anchors", anchors}});
}
