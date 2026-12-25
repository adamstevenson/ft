// JSON with half of a character that is written as two escapes: the error gives its place.
#include "testCase.h"

namespace {
	void halfCharacters(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> halves = {
			{R"("\ud83d")", R"(line 2, column 7: \ud83d is the first half of a character)"},
			{R"("\ud83dx")", R"(line 2, column 7: \ud83d is the first half of a character)"},
			{R"("\ud83d\u0041")", R"(line 2, column 7: \ud83d is the first half of a character)"},
			{R"("ab\uDE00")", R"(line 2, column 9: \uDE00 is the second half of a character without the first)"},
		};
		for(const auto& [value, words] : halves) {
			const programAnswer answer = test.ft({"json", "--stdin"}, {.input = "{\n\"a\": " + value + "\n}\n"});
			test.answers(value + " is refused at its place", answer, 2, words);
		}
		test.answers("both halves are one character",
			test.ft({"json", "--stdin", "--path", "a"}, {.input = R"({"a": "\ud83d\uDE00"})"}), 0, "😀");
		test.answers("and an error after them has its own place",
			test.ft({"json", "--stdin"}, {.input = R"({"a": "\ud83d\ude00", x})"}), 2, "line 1, column 23");
	}

	const testGroup GROUP("support", {{"halves of a character in JSON", halfCharacters}});
}
