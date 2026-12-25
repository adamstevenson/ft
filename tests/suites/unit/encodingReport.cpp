// ft encoding: the charset, line endings and hidden characters of files, and their conversion.
#include "encoding.h"
#include "regex.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void writeFiles(testCase& test) {
		test.write("utf8.txt", "h\u00E9llo\n\tindent\n");
		test.write("crlf.txt", "a\r\nb\r\n");
		test.write("mixed.txt", "a\r\nb\nc");
		test.write("latin.txt", "caf\xE9\r\n");
		test.write("bom.txt", "\xEF\xBB\xBFhi\n");
		test.write("u16.txt", "\xFF\xFE" + encoding::converted("hi\n", "UTF-16LE", "UTF-8").value_or(""));
		test.write("ctl.txt", "a\x07" "b\nzero\u200Bwidth\n");
		test.write("spaces.txt", "x\n  a\n\tb\n");
		test.write("bin.dat", std::string("\x00\x01\x02" "binary", 9));
	}

	void reports(testCase& test) {
		writeFiles(test);
		const programAnswer run = test.ft({"encoding", "*.txt", "bin.dat"});
		const std::string& out = run.output;
		test.check("encoding says how many files need attention first",
			run.exit == 0 && text::startsWith(out, "checked 9 files"), run.all());
		test.check("encoding reports clean UTF-8 with LF and tabs", regex::matches(R"(~^utf8\.txt: UTF-8; no BOM; LF line)"
			R"( endings \(2\); final newline; tab indentation \(1 line\); no hidden characters$~m)", out), out);
		test.check("encoding counts CRLF endings", run.says("crlf.txt: ASCII; no BOM; CRLF line endings (2)"), out);
		test.check("encoding reports mixed endings and a missing final newline",
			run.says("mixed line endings (1 CRLF, 1 LF); no final newline"), out);
		test.check("encoding guesses Latin-1 and names the first byte that is not UTF-8",
			run.says("latin.txt: Latin-1 likely, not UTF-8 (byte 0xE9 at 1:4)"), out);
		test.check("encoding reports a UTF-8 BOM", run.says("bom.txt: ASCII; UTF-8 BOM"), out);
		test.check("encoding reads UTF-16 with a BOM", run.says("u16.txt: UTF-16LE; UTF-16LE BOM; LF line endings (1)"), out);
		test.check("encoding names hidden characters with their first positions",
			run.says("U+0007 BEL at 1:2") && run.says("U+200B ZERO WIDTH SPACE at 2:5"), out);
		test.check("encoding reports mixed indentation", run.says("mixed indentation (1 tab, 1 space line)"), out);
		test.check("encoding skips a binary file", run.says("bin.dat: binary (NUL bytes), skipped"), out);
	}

	void conversions(testCase& test) {
		writeFiles(test);
		const programAnswer guessed = test.ft({"encoding", "--to-utf8", "latin.txt"});
		test.check("encoding refuses to convert a guessed charset without from",
			guessed.exit == 1 && guessed.complains("from") && test.read("latin.txt") == "caf\xE9\r\n", guessed.errors);
		const programAnswer converted = test.ft({"encoding", "--to-utf8", "--to-lf", "--from", "latin1", "latin.txt",
			"crlf.txt", "bom.txt", "u16.txt"});
		test.check("encoding converts to UTF-8 and LF and says what changed",
			converted.exit == 0 && test.read("latin.txt") == "caf\u00E9\n" && test.read("crlf.txt") == "a\nb\n"
			&& test.read("bom.txt") == "hi\n" && test.read("u16.txt") == "hi\n"
			&& text::startsWith(converted.output,
				"rewrote latin.txt, crlf.txt, bom.txt, u16.txt on disk: converted 4 of 4 files")
			&& converted.says("latin.txt: ISO-8859-1 to UTF-8, CRLF to LF (1 line)"), converted.all());
		const programAnswer nothing = test.ft({"encoding", "--to-utf8", "--to-lf", "utf8.txt"});
		test.check("encoding convert with nothing to do exits 2",
			nothing.exit == 2 && text::startsWith(nothing.output, "nothing to convert"), nothing.all());
		const programAnswer recorded = test.ft({"--records", "encoding", "crlf.txt"});
		test.check("encoding --records hands on path TAB charset TAB endings rows",
			text::startsWith(recorded.json()["data"].text(), "crlf.txt\tASCII\tLF"), recorded.output);
	}

	void folders(testCase& test) {
		test.write("crlf.txt", "a\r\nb\r\n");
		test.write("docs/readme.md", "a\r\n");
		test.write("docs/node_modules/dep.js", "x\n");
		test.makeLink(test.pathOf("crlf.txt"), "docs/link.txt");
		const programAnswer run = test.ft({"encoding", "docs"});
		test.check("encoding walks a folder for its files, less node_modules and symlinks, and says what it skipped",
			run.exit == 0 && text::startsWith(run.output, "checked 1 file;")
			&& run.says("docs/readme.md: ASCII; no BOM; CRLF line endings (1)") && !run.says("dep.js") && !run.says("link.txt")
			&& text::contains(run.all(), "skipped docs/node_modules; name a path inside it to check it"), run.all());
	}

	void conversionsThatFail(testCase& test) {
		for(const std::string name : {"a/1.txt", "b/2.txt", "b/3.txt"}) test.write(name, "x\r\n");
		test.makeFolder("b", 0500);
		const programAnswer run = test.ft({"encoding", "--to-lf", "a/1.txt", "b/2.txt", "b/3.txt"});
		const programAnswer none = test.ft({"encoding", "--to-lf", "b/2.txt", "b/3.txt"});
		test.makeFolder("b", 0700);
		if(::geteuid() == 0) return;
		test.answers("only what was written is said to be", run, 1, "rewrote a/1.txt on disk: converted 1 of 3 files; "
			"b/2.txt, b/3.txt are as they were: cannot create temp file next to b/2.txt: Permission denied");
		test.check("with its row alone", run.says("\na/1.txt: CRLF to LF (1 line)") && !run.says("b/2.txt: CRLF"), run.all());
		test.same("and the rest is as it was", test.read("b/2.txt") + test.read("b/3.txt"), "x\r\nx\r\n");
		test.check("when none can be written, that is all it says", none.exit == 1 && !none.says("rewrote"), none.all());
	}

	void fromAlone(testCase& test) {
		test.write("a.txt", "x\r\n");
		for(const Strings& flags : {Strings{"--from", "nosuch"}, {"--to-lf", "--from", "nosuch"}}) {
			Strings arguments = flags;
			arguments.insert(arguments.begin(), "encoding");
			arguments.push_back("a.txt");
			test.answers("refused: " + text::join(" ", flags), test.ft(arguments), 1, "so it needs to_utf8");
		}
		test.same("and nothing is converted", test.read("a.txt"), "x\r\n");
		test.write("n\nl/x.txt", "x\r\n");
		test.answers("a name with a line break keeps to its row", test.ft({"encoding", "n\nl"}), 0, "\nn\\nl/x.txt: ASCII");
		test.answers("and so when it is converted", test.ft({"encoding", "--to-lf", "n\nl"}), 0, "\nn\\nl/x.txt: CRLF");
	}

	const testGroup GROUP("unit", {{"encoding of files", reports}, {"encoding converted", conversions},
		{"conversions that fail", conversionsThatFail}, {"a charset to convert from alone", fromAlone},
		{"encoding of a folder", folders}});
}
