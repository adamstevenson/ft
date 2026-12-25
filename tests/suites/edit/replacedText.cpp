// replace, rereplace and setlines: line endings, windows, charsets and whole characters.
#include "diffPrinter.h"
#include "editChecks.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "streamReplaceEngine.h"
#include "wallClock.h"

#include <unistd.h>

using namespace editChecks;

namespace {
	void mixedLineEndings(testCase& test) {
		const std::string mixed = "a\r\nb\nc\r\nd\n";
		test.same("batch keeps the ending of every line it leaves",
			batched(test, mixed, {{"replace", "c"}, {"with", "C\nC2"}}), "a\r\nb\nC\r\nC2\r\nd\n");
		test.same("also where the first line ends in \\n",
			batched(test, "a\nb\r\nc\r\nd\n", {{"replace", "b\nc"}, {"with", "B\nC\nD"}}), "a\nB\r\nC\r\nD\r\nd\n");
		test.same("a window keeps them", replaced(test, mixed, {"rereplace", "--window", "2", "c", "C"}), "a\r\nb\nC\r\nd\n");
		test.same("so does a pattern over the whole file", replaced(test, mixed, {"rereplace", "-s", "b\\nc", "B\nx\nC"}),
			"a\r\nB\nx\r\nC\r\nd\n");
		test.same("a line inserted by replace ends like the one it is in", replaced(test, mixed, {"replace", "b", "b\nb2"}),
			"a\r\nb\nb2\nc\r\nd\n");
		test.write("setlines.txt", mixed);
		test.ft({"setlines", "setlines.txt", "2", "3"}, {.input = "x\ny\nz\n"});
		test.same("setlines gives a line the ending of the one it replaces", test.read("setlines.txt"),
			"a\r\nx\ny\r\nz\r\nd\n");
	}

	void windowsLineEndings(testCase& test) {
		test.same("\\r\\n in a replacement is one line ending in a CRLF file",
			replaced(test, "a\r\nb\r\n", {"replace", "a", "x\r\ny"}), "x\r\ny\r\nb\r\n");
		test.same("by a pattern too", replaced(test, "a\r\nb\r\n", {"rereplace", "a$", "x\r\ny"}), "x\r\ny\r\nb\r\n");
		test.write("setlines.txt", "a\r\nb\r\n");
		test.ft({"setlines", "setlines.txt", "1", "1"}, {.input = "x\r\ny\r\n"});
		test.same("and in a block for setlines", test.read("setlines.txt"), "x\r\ny\r\nb\r\n");
		test.answers("replace says why a \\r is not found at the end of a CRLF line",
			runReplace(test, "a\r\nb\r\n", {"replace", "a\rb", "x"}), 2, "to_lf");
		test.answers("rereplace says why a \\r is not found at the end of a CRLF line",
			runReplace(test, "a\r\nb\r\n", {"rereplace", "a\\r$", "x"}), 2, "to_lf");
		test.same("\\r\\n in a search is one line ending in a CRLF file",
			replaced(test, "a\r\nb\r\nc\r\n", {"replace", "a\r\nb", "x"}), "x\r\nc\r\n");
	}

	void windows(testCase& test) {
		struct search {
			std::string pattern;
			std::string with;
			std::string content;
		};
		const std::vector<search> searches = {{"^a", "X", "aaa b\naab\n"}, {"\\d*", "N", "xx1\n\nxx1"},
			{"(?<=o)b|foo", "Z", "foobar\nob\n"}, {"(a)|(b)", R"([$2${1}\\])", "ab\nba\n"}, {"x?", "-", "é\n"},
			{"x*?", "-", "axxb\n"}, {"a$", "X", "a\nba\nab\n"}, {"^$", "-", "a\n\nb\n"}};
		for(const auto& [pattern, with, content] : searches) {
			test.same("--window finds what a line by line search does for /" + pattern + "/",
				replaced(test, content, {"rereplace", "--window", "3", pattern, with}),
				replaced(test, content, {"rereplace", pattern, with}));
		}
		test.same("what \\K keeps may stand on the line before",
			replaced(test, "a\nb\na\nb\na\nb\nc\n", {"rereplace", "--window", "2", "a\\n\\Kb", "X"}), "a\nX\na\nX\na\nX\nc\n");
		test.same("the start of every line takes a prefix through a window",
			replaced(test, "a\n\nb\n", {"rereplace", "-m", "--window", "2", "^", "# "}), "# a\n# \n# b\n");
		test.same("a match over two lines leaves the search in the middle of the second",
			replaced(test, "a\nab\na\nb\n", {"rereplace", "--window", "2", "a\\nb?", "."}), ".ab\n.\n");
	}

	void latinText(testCase& test) {
		const std::string content = "caf\xE9 one\n";
		test.same("replace writes a Latin-1 file in Latin-1", replaced(test, content, {"replace", "one", "été"}),
			"caf\xE9 \xE9t\xE9\n");
		test.same("finds UTF-8 text in it", replaced(test, content, {"replace", "café", "tea"}), "tea one\n");
		test.same("and by a pattern", replaced(test, content, {"rereplace", "[éè]", "è"}), "caf\xE8 one\n");
		test.answers("text the charset has no byte for is refused", runReplace(test, content, {"replace", "one", "→"}), 1,
			"has no byte for");

		test.write("block.txt", "caf\xE9\ntwo\n");
		test.answers("setlines writes a Latin-1 file in Latin-1",
			test.ft({"setlines", "block.txt", "2", "2"}, {.input = "été\n"}), 0, "ISO-8859-1");
		test.same("and its lines hold no UTF-8", test.read("block.txt"), "caf\xE9\n\xE9t\xE9\n");
	}

	void strayBytes(testCase& test) {
		const std::string damaged = "café über naïve\nstray \xE9\none\n";
		test.same("UTF-8 with one stray byte stays UTF-8", replaced(test, damaged, {"replace", "one", "été"}),
			text::replace("one", "été", damaged));
		test.same("in a batch too", batched(test, damaged, {{"replace", "one"}, {"with", "→"}}),
			text::replace("one", "→", damaged));
		test.write("damaged.txt", damaged);
		test.answers("and encoding names the byte", test.ft({"encoding", "damaged.txt"}), 0,
			"UTF-8 with stray bytes (the first is 0xE9 at 2:7)");
	}

	// A pattern takes whole characters, and a byte that is no part of one as one of its own.
	void wholeCharacters(testCase& test) {
		test.same("a dot in rereplace takes a whole character",
			replaced(test, "zürich\n", {"rereplace", "z.", "Z"}), "Zrich\n");
		test.same("so does [^x]", replaced(test, "éaé\n", {"rereplace", "[^a\\n]", "-"}), "-a-\n");
		test.same("and an empty match is never inside one",
			replaced(test, "éè\n", {"rereplace", "--window", "2", "(?=.)", "|"}), "|é|è\n");
		test.same("a batch pattern takes one",
			batched(test, "café\n", {{"replace re", "^.{4}$"}, {"with", "tea"}}), "tea\n");
		test.same("beside a stray byte, which is one of its own",
			replaced(test, "üüü \xE9 b\n", {"rereplace", " . ", "_"}), "üüü_b\n");
		test.same("the text around a stray byte is left alone",
			replaced(test, "üü \xE9\xE9 éb\n", {"rereplace", "(.)b", "<$1>"}), "üü \xE9\xE9 <é>\n");
		test.same("a pattern that names bytes is matched with bytes", replaced(test, "éa\n", {"rereplace", "\\xC3.", "e"}),
			"ea\n");
	}

	void filesNamedTwice(testCase& test) {
		test.write("named.txt", "one\n");
		test.makeLink("named.txt", "namedAgain.txt");
		test.answers("a file named twice is counted once",
			test.ft({"replace", "--expect", "1", "one", "two", "named.txt", "./named.txt", "namedAgain.txt"}), 0,
			"1 replacement");
		test.same("and edited once", test.read("named.txt"), "two\n");
	}

	// Takes away the new content of two.txt once that is written, so two.txt cannot be replaced.
	class loseContentOfSecond : public literalReplacer {
	public:
		using literalReplacer::literalReplacer;

	protected:
		void useSearchFor(const std::string& path) override {
			literalReplacer::useSearchFor(path);
			if(path != "c/three.txt") return;
			for(const std::string& written : files::matching("b/.ft-*")) files::removeFile(written);
		}
	};

	void oneOfThreeFails(testCase& test) {
		const Strings paths = {"a/one.txt", "b/two.txt", "c/three.txt"};
		for(const std::string& path : paths) test.write(path, "old\n");
		ftReport::start(true);
		loseContentOfSecond replacer("old", "new");
		// The check of the new content would already miss it.
		flagValues flags;
		flags.set("--allow-invalid");
		const std::optional<ftError> error = failureOf([&]() { streamReplaceEngine::run(paths, flags, replacer); });
		if(!error) test.stop("the second file was replaced");
		test.check("a file that cannot be replaced is told, with what is written and what is not",
			text::startsWith(error->message, "cannot replace: b/two.txt: ")
			&& text::contains(error->message, "written before that: a/one.txt")
			&& text::contains(error->message, "not written either: c/three.txt"), error->message);
		test.check("and nothing was called done before", !ftReport::answerSoFar().verdict);
		test.same("the first is written", test.read("a/one.txt"), "new\n");
		test.same("the last is not", test.read("c/three.txt"), "old\n");
	}

	void linesOfPlusSigns(testCase& test) {
		const programAnswer run = runReplace(test, "a\n-- old\nb\n", {"replace", "--diff", "-- old", "++i;"});
		test.check("a diff holds a line of -- and one of ++", run.says("--- old\n") && run.says("+++i;\n"), run.output);
		const std::string diff = run.output.substr(run.output.find("--- replaced"));
		const std::string numbered = diffPrinter::withNewLineNumbers(diff);
		test.check("and the numbers count both",
			text::contains(numbered, "-    | -- old\n+   2| ++i;\n    3| b\n"), numbered);
	}

	void pathOfTwoLines(testCase& test) {
		test.write("two\nlines.txt", "one\n");
		test.answers("a line break in a path leaves the row whole",
			test.ft({"replace", "one", "two", "two\nlines.txt"}), 0, "\ntwo\\nlines.txt: 1 replacement(s)\n");
	}

	void pathsWithPlaceholders(testCase& test) {
		test.write("{ext}.txt", "here\n");
		test.ft({"replace", "--expand", "here", "{basename} {stem} {ext} {other}", "{ext}.txt"});
		test.same("a placeholder in the path stands as it is", test.read("{ext}.txt"), "{ext}.txt {ext} txt {other}\n");
	}

	void wrongNumbers(testCase& test) {
		test.write("lines.txt", "a\nb\nc\n");
		test.answers("setlines takes no 2x for a line",
			test.ft({"setlines", "lines.txt", "1", "2x"}, {.input = "x\n"}), 1, "<end> takes a whole number, not '2x'");
		test.answers("nor --expect 1x", test.ft({"replace", "--expect", "1x", "a", "b", "lines.txt"}), 1,
			"--expect takes a whole number, not '1x'");
		test.same("and nothing is written", test.read("lines.txt"), "a\nb\nc\n");
	}

	void wordsOfOtherCounts(testCase& test) {
		const programAnswer answer = runReplace(test, "aaa\nb\naa\n", {"replace", "--expect", "3", "aa", "x"});
		test.answers("as many lines are named as matches were found", answer, 2,
			"expected 3 replacement(s) but found 2 — nothing written\n  matches are at line(s) 1, 3\n");
	}

	void wordsOfMisses(testCase& test) {
		const std::string anchor = text::repeat("x", 66) + "é" + text::repeat("y", 20);
		const programAnswer cut = runBatch(test, "other\n", {{"replace", anchor}, {"with", "z"}});
		test.answers("a long anchor is cut between characters", cut, 2, text::repeat("x", 66) + "...'");
		test.write("ahead.txt", "text\n");
		test.setTime("ahead.txt", wallClock::now() + 3600);
		const programAnswer ahead = test.ft({"replace", "nowhere", "x", "ahead.txt"});
		test.check("a file from a clock that is ahead was not modified -3600 seconds ago",
			ahead.exit == 2 && !text::contains(ahead.all(), " ago"), ahead.all());
	}

	void reasons(testCase& test) {
		test.answers("write says why a folder cannot be made",
			test.ft({"write", "--parents", "/proc/none/file.txt"}, {.input = "x\n"}), 1,
			"cannot create directory: /proc/none: No such file or directory");
		if(::geteuid() == 0) return;
		test.write("locked.txt", "x\n");
		files::setMode("locked.txt", 0);
		test.answers("and replace why a file cannot be read", test.ft({"replace", "x", "y", "locked.txt"}), 1,
			"cannot read: locked.txt: Permission denied");
	}

	const testGroup GROUP("edit", {{"mixed line endings", mixedLineEndings}, {"CRLF line endings", windowsLineEndings},
		{"windows", windows}, {"Latin-1 text", latinText}, {"stray bytes", strayBytes},
		{"replacements take whole characters", wholeCharacters}, {"files named twice", filesNamedTwice},
		{"one of three files that cannot be replaced", oneOfThreeFails}, {"lines of ++ and --", linesOfPlusSigns},
		{"a path of two lines", pathOfTwoLines}, {"placeholders in a path", pathsWithPlaceholders},
		{"numbers that are none", wrongNumbers},
		{"words of another number of matches", wordsOfOtherCounts}, {"words of misses", wordsOfMisses},
		{"reasons of failures", reasons}});
}
