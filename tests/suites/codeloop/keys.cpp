// The keys of Claude Code leave no trace in the environment of a process that has forgotten them.
#include "claudeKeys.h"
#include "process.h"
#include "testCase.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>

namespace {
	void forgottenKeys(testCase& test) {
		// The environment holds this text itself, as it holds what the process was started with.
		static char entry[] = "ANTHROPIC_API_KEY=made-up";
		constexpr std::size_t NAME_LENGTH = sizeof("ANTHROPIC_API_KEY=") - 1;
		if(::putenv(entry) != 0) test.stop("the variable cannot be set");
		test.same("a key that is there is named with an empty value", claudeKeys::emptied()["ANTHROPIC_API_KEY"], "");
		claudeKeys::forget();
		test.same("the variable is gone", process::environmentValue("ANTHROPIC_API_KEY"), "");
		test.check("and its value is wiped, not only taken off the list",
			std::all_of(entry + NAME_LENGTH, std::end(entry), [](char byte) { return byte == '\0'; }));
		test.same("no key is named any more", claudeKeys::emptied().size(), 0);
	}

	const testGroup GROUP("codeloop", {{"forgotten keys", forgottenKeys}});
}
