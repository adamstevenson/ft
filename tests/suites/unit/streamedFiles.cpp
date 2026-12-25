// A file larger than the memory allowed is edited and searched as a stream.
#include "testCase.h"

namespace {
	constexpr int LINES = 400000;
	// Reading the 20 MB file whole and writing its copy takes more than the 32 MB this leaves over what the program's code
	// and libraries take.
	constexpr long long LOW_MEMORY_KILOBYTES = 32 * 1024 + 65536;

	void lowMemory(testCase& test) {
		std::string content;
		for(int number = 1; number <= LINES; number++) {
			content += "line " + std::to_string(number) + " status=oldvalue padding padding padding\n";
		}
		test.write("big.log", content);
		const programOptions limited = {.addressSpaceKilobytes = LOW_MEMORY_KILOBYTES};

		const programAnswer replaced = test.ft({"replace", "--diff", "status=oldvalue", "status=newvalue", "big.log"},
			limited);
		test.check("big replace succeeds under a 32M memory limit", replaced.exit == 0, replaced.all());
		test.check("big replace reports the full count", replaced.says("400000 replacement"), replaced.output);
		test.check("big replace prints samples, not a full diff", replaced.output.size() < 20000, replaced.output);
		const programAnswer counted = test.ft({"grep", "-c", "status=newvalue", "big.log"}, limited);
		test.check("big grep -c streams under a 32M memory limit", counted.exit == 0
			&& counted.says(": 400000 matching lines"), counted.all());
		const programAnswer leftover = test.ft({"grep", "status=oldvalue", "big.log"}, limited);
		test.check("big grep finds no leftover old values", leftover.exit == 2, leftover.all());
	}

	const testGroup GROUP("unit", {{"a large file in little memory", lowMemory}});
}
