// The part of a file that ft show is asked for: a span between two patterns, and what names no part or two of them.
#include "testCase.h"

namespace {
	void sameAnchorTwice(testCase& test) {
		test.write("front.md", "a\n---\nx\n---\ny\n");
		test.same("a span ends at the first match after the line it starts at",
			test.ft({"show", "--from", "/---/", "--to", "/---/", "front.md"}).output,
			"front.md: lines 2-4 of 5\n2:---\n3:x\n4:---\n");
		test.answers("a match in the first line alone is none",
			test.ft({"show", "--from", "/x/", "--to", "/x/", "front.md"}), 1,
			"no line matching /x/ after the --from line");
	}

	void unusableRanges(testCase& test) {
		test.write("lines.txt", "a\nb\nc\nd\n");
		const std::vector<std::pair<Strings, std::string>> calls = {
			{{"lines.txt", "abc"}, "start takes a whole number, not 'abc'"},
			{{"lines.txt", "3", "4x"}, "end takes a whole number, not '4x'"},
			{{"--to", "c", "lines.txt"}, "--to needs --from"},
			{{"--last", "2", "--around", "b", "lines.txt"}, "--around and --last each name a part of the file"},
			{{"--bytes", "2", "--from", "b", "lines.txt"}, "--from and --bytes each name a part of the file"},
			{{"--last", "2", "lines.txt", "1"}, "line numbers and --last each name a part of the file"},
		};
		for(const auto& [given, words] : calls) {
			Strings arguments = {"show"};
			arguments.insert(arguments.end(), given.begin(), given.end());
			test.answers("show refuses " + text::join(" ", given), test.ft(arguments), 1, words);
		}
	}

	const testGroup GROUP("unit", {{"a span between two matches of one pattern", sameAnchorTwice},
		{"ranges that name no part of a file", unusableRanges}});
}
