// ft batch: which place each command of it means, and which file.
#include "editChecks.h"
#include "files.h"
#include "process.h"
#include "testEnvironment.h"

using namespace editChecks;

namespace {
	void addresses(testCase& test) {
		const std::string lines = numberedLines(1, 20);
		test.same("an address above an anchor edit is not shifted by it",
			batched(test, lines, {{"replace", "15"}, {"with", "x\ny\nz"}, {"delete L5", ""}}),
			text::replace("\n15\n", "\nx\ny\nz\n", text::replace("\n5\n", "\n", lines)));
		test.same("one below it is", batched(test, lines, {{"replace", "4\n5\n6"}, {"with", "x\ny"}, {"delete L15", ""}}),
			text::replace("\n4\n5\n6\n", "\nx\ny\n", text::replace("\n15\n", "\n", lines)));
		test.answers("addresses that overlap are refused",
			runBatch(test, numberedLines(1, 10), {{"replace L4-6", "X"}, {"replace L5", "Y"}}), 2, "line 5");
		test.same("addresses may come in any order",
			batched(test, numberedLines(1, 6), {{"delete L5", ""}, {"replace L1", "a\nb"}, {"replace L3", "c"}}),
			"a\nb\n2\nc\n4\n6\n");
	}

	void hints(testCase& test) {
		const std::string block = numberedLines(1, 7) + "mark\n";
		const std::string marked = text::repeat(block, 5);
		const std::string expected = block + text::replace("mark", "here", block) + block + block;
		test.same("a hint counts the lines of the file as given",
			batched(test, marked, {{"delete L1-8", ""}, {"replace @24", "mark"}, {"with", "here"}}), expected);
		test.same("a hint past a thousand sites is still held to its line",
			batched(test, text::repeat("}\n", 1005), {{"replace @1003", "}"}, {"with", "x"}}),
			text::repeat("}\n", 1002) + "x\n}\n}\n");
		test.same("neighbouring lines trade their values, each pinned by its own line",
			batched(test, "0\nkey left\nkey right\nkey bottom\n", {{"replace @2", "key left"}, {"with", "key right"},
				{"replace @3", "key right"}, {"with", "key bottom"}, {"replace @4", "key bottom"}, {"with", "key left"}}),
			"0\nkey right\nkey bottom\nkey left\n");
		test.same("and so they do below lines the batch added",
			batched(test, "0\nkey left\nkey right\n", {{"replace", "0"}, {"with", "0\n0\n0"}, {"replace @2", "key left"},
				{"with", "key right"}, {"replace @3", "key right"}, {"with", "key left"}}),
			"0\n0\n0\nkey right\nkey left\n");
		test.answers("a hint between two sites and on neither chooses none",
			runBatch(test, "q\nz\nq\n", {{"replace @2", "q"}, {"with", "x"}}), 2, "ambiguous");
		test.answers("nor does one on a line that holds the anchor twice",
			runBatch(test, "q q\nz\nq\n", {{"replace @1", "q"}, {"with", "x"}}), 2, "ambiguous");
		const std::string before = text::repeat("}\n", 2000) + text::repeat("x\n", 10);
		test.same("and finds the one that is there",
			batched(test, before + "}\n", {{"replace @2011", "}"}, {"with", "last"}}), before + "last\n");
	}

	void hintsPastTheEnd(testCase& test) {
		const std::string content = "1\nfoo\n" + numberedLines(3, 12) + "foo\n";
		for(const std::string& hint : Strings{"@100", "@9223372036854775807"}) {
			test.answers("the site nearest " + hint + " is named by its line",
				runBatch(test, content, {{"replace " + hint, "foo"}, {"with", "x"}}), 2, "(nearest: line 13)");
			test.answers("and the match of a pattern nearest " + hint,
				runBatch(test, content, {{"replace re " + hint, "^foo$"}, {"with", "x"}}), 2, "the nearest is line 13");
		}
		test.same("a hint just past the end is near the last line",
			batched(test, content, {{"replace @15", "foo"}, {"with", "x"}}), "1\nfoo\n" + numberedLines(3, 12) + "x\n");
	}

	void deletions(testCase& test) {
		test.answers("a replace followed by another command has no replacement",
			runBatch(test, "a\nb\n", {{"replace", "a"}, {"replace", "b"}, {"with", "c"}}), 1, "unpaired");
		test.same("a word deleted at the start of a line leaves its indentation",
			batched(test, "\t\tfoo bar\n", {{"delete", "foo "}}), "\t\tbar\n");
		test.same("a whole line deleted takes it along", batched(test, "a\n\t\tfoo\nb\n", {{"delete", "foo"}}), "a\nb\n");
		test.answers("a pattern PCRE gives up on is not one that matched no line",
			runBatch(test, text::repeat("a", 60) + "\nb\n",
				{{"replace re", "(*LIMIT_MATCH=10)(*NO_JIT)(a+)+c|b"}, {"with", "x"}}), 1, "regex engine failed");
	}

	void everyOccurrence(testCase& test) {
		const std::string content = "a\n\t\t\nb\n\tc\n";
		test.same("every tab is deleted and no text written twice",
			batched(test, content, {{"delete all", "\t"}}), "a\nb\nc\n");
		test.same("also by an empty replacement", batched(test, content, {{"replace all", "\t"}, {"with", ""}}), "a\nb\nc\n");
		test.same("and far into the file, for an anchor that ends in blanks",
			batched(test, "a long header line\nfoo;\n  foo;\n  \nbar\nbaz\n", {{"delete all", "foo;\n  "}}),
			"a long header line\nbar\nbaz\n");
		test.same("a no-break space before the anchor is no indentation",
			batched(test, "a\n\u00A0foo\nb\n", {{"delete", "foo"}}), "a\n\u00A0\nb\n");
	}

	// A command that names a line means the line of the file as given, whatever edits before it did, in LF and CRLF alike.
	void lineNumbers(testCase& test) {
		struct numberedEdit {
			std::string label;
			std::string content;
			sections commands;
			std::string after;
		};
		const std::vector<numberedEdit> edits = {
			{"two edits in one line", "a b c\nd\ne\n", {{"replace all", " "}, {"with", "-"}, {"replace L3", "E"}},
				"a-b-c\nd\nE\n"},
			{"edits that each add a line to one", "p,q,r\nc\nd\n", {{"replace all", ","}, {"with", ",\n"}, {"replace L3", "D"}},
				"p,\nq,\nr\nc\nD\n"},
			{"edits that join lines", "a;\nb;\nc\nd\n", {{"replace all", ";\n"}, {"with", " "}, {"replace L4", "D"}},
				"a b c\nD\n"}};
		for(const auto& [label, content, commands, after] : edits) {
			test.same("a line keeps its number below " + label, batched(test, content, commands), after);
			test.same(label + ", with CRLF", batched(test, text::replace("\n", "\r\n", content), commands),
				text::replace("\n", "\r\n", after));
		}
		test.same("blank lines at the end of a replacement by number are kept",
			batched(test, "a\nb\nc\n", {{"replace L2", "B\n\n"}}), "a\nB\n\n\nc\n");
		test.same("a pattern's replacement loses the line break of its own line and no more",
			batched(test, "a\nb\nc\n", {{"replace re", "^b$"}, {"with", "B\n\n"}}), "a\nB\n\nc\n");
	}

	void scopes(testCase& test) {
		test.write("scope/a.txt", "a = 1\n");
		test.write("scope/sub/a.txt", "a = 1\n");
		const programAnswer alone = test.ft({"batch", "scope/a.txt", "scope/sub/a.txt"},
			{.input = batchOf({{"replace in scope/a.txt", "1"}, {"with", "2"}})});
		test.same("a filter that is the path of a file is for that one alone",
			Strings{std::to_string(alone.exit), test.read("scope/a.txt"), test.read("scope/sub/a.txt")},
			Strings{"0", "a = 2\n", "a = 1\n"});

		test.write("scope/real/file.txt", "one\n");
		test.makeLink("real", "scope/linked");
		test.answers("a filter that names a file through a link finds it", test.ft({"batch", "scope/linked/file.txt"},
			{.input = batchOf({{"replace in scope/linked/file.txt", "one"}, {"with", "two"}})}), 0, "1 edit");
		test.same("and edits it", test.read("scope/real/file.txt"), "two\n");
		test.makeLink("real/file.txt", "scope/alias.txt");
		test.write("scope/other.txt", "two\n");
		test.answers("also in a batch of several, where none is skipped in silence",
			test.ft({"batch", "scope/alias.txt", "scope/other.txt"},
				{.input = batchOf({{"replace in scope/alias.txt", "two"}, {"with", "three"}, {"replace in other.txt", "two"},
					{"with", "four"}})}), 0, "2 edit");
		test.same("each edited by its own command", test.read("scope/real/file.txt") + test.read("scope/other.txt"),
			"three\nfour\n");
		test.answers("a filter no file fits is refused",
			test.ft({"batch", "scope/other.txt"}, {.input = batchOf({{"replace in *.php", "four"}, {"with", "x"}})}), 1, "php");
	}

	void filesOfABatch(testCase& test) {
		test.write("twice.txt", "a\nb\n");
		for(const std::string& again : Strings{"twice.txt", "./twice.txt"}) {
			test.answers("a batch refuses a file given again as " + again,
				test.ft({"batch", "twice.txt", again}, {.input = batchOf({{"replace", "a"}, {"with", "a\nx"}})}), 1, "twice");
		}
		test.same("and leaves it as it was", test.read("twice.txt"), "a\nb\n");

		startedProgram batch = waitingForMore({"batch", "twice.txt"}, batchOf({{"replace", "a"}, {"with", "x"}}));
		test.write("twice.txt", "a\nc\n");
		batch.closeInput();
		batch.ending();
		test.same("a batch reads its file once the batch is read", test.read("twice.txt"), "x\nc\n");
	}

	// The syntax check of a .php file is what needs the temporary file.
	void uncheckedResult(testCase& test) {
		if(process::find("php").empty()) return;
		test.write(".php", "kept\n");
		test.write("checked.php", "<?php\n$a = 1;\n");
		test.answers("a result that cannot be checked is not written",
			test.ft({"batch", "checked.php"}, {.input = batchOf({{"replace", "1"}, {"with", "2"}}),
				.environment = testEnvironment::with({{"TMPDIR", test.pathOf("noSuchFolder")}})}), 1, "nothing was written");
		test.check("and no file named by its extension alone is removed", files::exists(".php"));
	}

	const testGroup GROUP("edit", {{"addresses in a batch", addresses}, {"hints in a batch", hints},
		{"hints past the end of the file", hintsPastTheEnd}, {"deletions in a batch", deletions},
		{"every occurrence", everyOccurrence},
		{"line numbers below other edits", lineNumbers}, {"commands for one file of several", scopes},
		{"the files of a batch", filesOfABatch}, {"a result that cannot be checked", uncheckedResult}});
}
