// What a file holds beside the text of its lines: a \r at their ends, and a byte order mark before the first.
#include "searchChecks.h"
#include "testCase.h"

namespace {
	const std::string MARK = "\xEF\xBB\xBF";
	const std::string EXPLAINED = "its lines in \\r\\n, which ft keeps apart from the text, so a \\r there is never found";

	void carriageReturns(testCase& test) {
		test.write("crlf.txt", "foo\r\nbar\r\n\r\nfoo \r\nbaz");
		test.write("lf.txt", "foo\nbar\n");
		for(const std::string pattern : {"\\r$", "\\r", "foo\\x0D"}) {
			test.answers(pattern + " is explained where nothing holds it", test.ft({"grep", pattern, "crlf.txt"}), 2,
				"crlf.txt ends " + EXPLAINED);
		}
		const programAnswer several = test.ft({"grep", "-l", "\\r$", "lf.txt", "crlf.txt"});
		test.answers("of several files those that have it are named", several, 2, "; crlf.txt ends " + EXPLAINED);
		test.check("and no other", !several.says("lf.txt, crlf.txt"), several.all());
		test.answers("a pattern beside one that matches is explained too",
			test.ft({"grep", "--queries", "crlf.txt"}, {.input = "bar\nfoo\\r$\n"}), 0, "note: crlf.txt ends " + EXPLAINED);
		test.answers("so is a search for the lines without it", test.ft({"grep", "-v", "\\r$", "crlf.txt"}), 0,
			"note: crlf.txt ends " + EXPLAINED);
		const programAnswer plain = test.ft({"grep", "\\r", "lf.txt"});
		test.check("a file that has none needs no word", !plain.says("keeps apart"), plain.all());
		const programAnswer other = test.ft({"grep", "nowhere", "crlf.txt"});
		test.check("nor does another pattern", !other.says("keeps apart"), other.all());
		const programAnswer optional = test.ft({"grep", "nowhere[^\\r\\n]\\r?$", "crlf.txt"});
		test.check("nor one that does not need it", !optional.says("keeps apart"), optional.all());
		const programAnswer backslash = test.ft({"grep", "C:\\\\\\\\run", "crlf.txt"});
		test.check("nor a backslash before an r", !backslash.says("keeps apart"), backslash.all());
	}

	void overLines(testCase& test) {
		test.write("crlf.txt", "foo\r\nbar\r\n\r\nfoo \r\nbaz");
		test.same("\\r\\n in a pattern over lines is one line ending",
			test.ft({"grep", "--multiline", "foo\\r\\nbar", "crlf.txt"}).lines(),
			Strings{"1 match in crlf.txt, each shown over the lines it spans", "1:foo", "2-bar"});
		test.answers("but one in a set is a character of its own",
			test.ft({"grep", "--multiline", "bar[^\\r\\n]*\\r\\n\\r\\nfoo", "crlf.txt"}), 0, "2:bar\n3-\n4-foo");
		test.answers("a \\r alone is explained", test.ft({"grep", "--multiline", "foo\\r$", "crlf.txt"}), 2,
			"crlf.txt ends " + EXPLAINED);
	}

	void byteOrderMark(testCase& test) {
		test.write("bom.txt", MARK + "foo\nbar\nfoot\n");
		test.write("wide.txt", searchChecks::inUtf16("foo\nbar\n"));
		test.same("^ stands behind a byte order mark", test.ft({"grep", "^foo", "bom.txt", "wide.txt"}).rows(),
			"bom.txt:1:foo  [2x pin @1]\nbom.txt:3:foot\nwide.txt:1:foo\n");
		test.answers("also for a match of the whole line", test.ft({"grep", "-o", "^foo$", "bom.txt"}), 0, "1:foo\n");
		test.same("a line that does not match is not one without a match", test.ft({"grep", "-v", "^foo", "bom.txt"}).rows(),
			"2:bar\n");
		test.answers("over lines", test.ft({"grep", "--multiline", "^foo\\nbar", "bom.txt"}), 0, "1:foo\n2-bar\n");
		test.answers("in blocks", test.ft({"grep", "--block", "^foo$", "bom.txt"}), 0, "1:foo\n");
		test.answers("a search for the mark finds it", test.ft({"grep", "-c", "^\\xEF\\xBB\\xBF", "bom.txt"}), 0,
			"1 matching line");
		test.makeFolder("tree");
		for(const std::string name : {"a", "b", "c", "d", "e"}) test.write("tree/" + name + ".txt", MARK + "foo\nbar\n");
		test.answers("a walk rules out no file for its mark", test.ft({"grep", "-r", "-l", "^foo$", "tree"}), 0,
			"5 of 5 files match");
		test.write("large.txt", MARK + "first line\n" + text::repeat("some other line\n", 400000));
		test.answers("nor does a file read in stretches", test.ft({"grep", "^first", "large.txt"}), 0, "1:first line");
		test.write("twice.txt", MARK + "foo\nfoo\n");
		test.answers("a line that stands again without a mark is tagged", test.ft({"grep", "^foo$", "twice.txt"}), 0,
			"1:foo  [2x pin @1]");
	}

	const testGroup GROUP("search", {{"carriage returns in a pattern", carriageReturns},
		{"line endings in a pattern over lines", overLines}, {"byte order marks", byteOrderMark}});
}
