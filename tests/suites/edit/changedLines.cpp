// What a batch does with a line that an edit before it changed, and with the blank lines around a block it deletes.
#include "editChecks.h"

namespace {
	using namespace editChecks;

	const std::string SIX = "one\ntwo\nthree\nfour\ntwo\nsix\n";

	void addressedAgain(testCase& test) {
		const editChecks::sections third = {{"replace", "three"}, {"with", "THREE"}};
		for(const std::pair<std::string, std::string>& second : editChecks::sections{{"replace L3", "drei"},
			{"delete L3", ""}, {"replace L2-4", "x"}}) {
			for(const std::string& lineEnd : Strings{"\n", "\r\n"}) {
				editChecks::sections commands = third;
				commands.push_back(second);
				const std::string content = text::replace("\n", lineEnd, SIX);
				const programAnswer answer = runBatch(test, content, commands);
				test.check(second.first + " is refused for a line that an anchor changed", answer.exit == 2
					&& answer.complains("line 3 is changed by an earlier edit") && test.read("batched.txt") == content,
					answer.all());
			}
		}
	}

	void stillTheirOwn(testCase& test) {
		test.same("a line that an anchor held as it is can be addressed", batched(test, SIX,
			{{"replace", "one\ntwo\nthree"}, {"with", "one\nTWO\nthree"}, {"replace L3", "drei"}}),
			"one\nTWO\ndrei\nfour\ntwo\nsix\n");
		test.same("a hint finds a changed line", batched(test, SIX,
			{{"replace @5", "two"}, {"with", "zwei"}, {"replace @5", "zwei"}, {"with", "deux"}}),
			"one\ntwo\nthree\nfour\ndeux\nsix\n");
	}

	void blankFirstLine(testCase& test) {
		test.same("a block deleted below a blank first line leaves one blank line",
			batched(test, "\nuse a;\n\nbody\n", {{"delete", "use a;"}}), "\nbody\n");
		test.same("with CRLF too", batched(test, "\r\nuse a;\r\n\r\nbody\r\n", {{"delete", "use a;"}}), "\r\nbody\r\n");
		test.same("one at the start leaves the blank line below it",
			batched(test, "use a;\n\nbody\n", {{"delete", "use a;"}}), "\nbody\n");
	}

	const testGroup GROUP("edit", {{"a changed line addressed again", addressedAgain},
		{"lines an edit left as they were", stillTheirOwn}, {"a deletion below a blank first line", blankFirstLine}});
}
