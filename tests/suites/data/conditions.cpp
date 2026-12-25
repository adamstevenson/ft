// How the conditions of table, tally, stats and json are read from the text given.
#include "testCase.h"

namespace {
	constexpr long long MOST_SECONDS = 6;

	programAnswer rowsWhere(const testCase& test, const std::string& condition) {
		return test.ft({"table", "--where", "rows.csv"}, {.input = condition, .processorLimit = MOST_SECONDS});
	}

	void quotedLogValues(testCase& test) {
		test.write("access.log",
			"1.1.1.1 - - [10/Oct/2026:13:55:36 +0000] \"GET /api/a HTTP/1.1\" 200 5\n"
			"2.2.2.2 - - [10/Oct/2026:13:55:37 +0000] \"POST /b HTTP/1.1\" 500 7\n");
		const std::vector<std::pair<std::string, std::string>> conditions = {{"method=\"GET\"", "1.1.1.1"},
			{"status=\"500\"", "2.2.2.2"}, {"path='/api/*'", "1.1.1.1"},
			{"status>='500' and method='POST'", "2.2.2.2"}};
		for(const auto& [condition, address] : conditions) {
			const programAnswer answer = test.ft({"tally", "--field", "ip", "--where", condition, "access.log"});
			test.answers("the log lines where " + condition, answer, 0, "1  " + address);
			test.check("are those alone for " + condition,
				text::contains(answer.verdict(), "1 value of ip from 1 of 2"), answer.all());
		}
	}

	void matchOperator(testCase& test) {
		test.write("rows.csv", "name,amount\nalpha,1\nbeta,2\n~x,3\n");
		test.answers("=~ matches as ~ does", rowsWhere(test, "name=~^al"), 0, "1 of 3 rows match name=~^al");
		test.answers("a quoted value may start with a tilde", rowsWhere(test, "name=\"~x\""), 0, "1 of 3 rows match");
	}

	void numbersWrittenOtherwise(testCase& test) {
		test.write("rows.csv", "name,amount\na,1200\nb,\"1,200\"\nc,5\n");
		const std::string held = "note: amount=1200: 1 cell holds the same number written otherwise (1,200)";
		test.answers("= says which numbers it left out", rowsWhere(test, "amount=1200"), 0, held);
		test.answers("!= says which numbers it kept", rowsWhere(test, "amount!=1200"), 0, "(1,200), which != keeps");
		const programAnswer plain = rowsWhere(test, "amount=5");
		test.check("and nothing where all are written alike", !plain.says("written otherwise"), plain.all());
	}

	// Each took many times as long as its text is long.
	void longConditions(testCase& test) {
		test.write("rows.csv", "name,amount\nalpha,1\n");
		for(const std::string& opener : Strings{"{a,", "[a,", "(a,", "\"a, "}) {
			test.answers("a condition full of " + opener, rowsWhere(test, "name=" + text::repeat(opener, 100000)), 2,
				"no row matches");
		}
		test.answers("a value with many blanks in it", rowsWhere(test, "name=a" + std::string(1500, ' ') + "b"), 2,
			"no row matches");
	}

	const testGroup GROUP("data", {{"quoted values of log fields", quotedLogValues}, {"the operator =~", matchOperator},
		{"numbers written otherwise", numbersWrittenOtherwise}, {"long conditions", longConditions, company::none}});
}
