// A command that takes only flags refuses any other word, in place of answering as if it were not there.
#include "answerWords.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void refused(testCase& test) {
		const std::string pid = std::to_string(::getpid());
		for(const std::string name : {"limits", "env", "mem", "sys", "service"}) {
			const programAnswer stray = test.ft({name, pid});
			test.check(name + " refuses a word that belongs to no flag", stray.exit == 1 && stray.output.empty()
				&& answerWords::hasAll(stray.errors, {"usage: ft " + name + " [--",
					"it takes flags only, not '" + pid + "'"}),
				stray.all());
			const programAnswer mistyped = test.ft({name, "--bogus"});
			test.check(name + " names a flag it does not have", mistyped.exit == 1
				&& mistyped.complains("'--bogus' is not a flag of ft " + name + "; its flags: --"), mistyped.all());
		}
		test.answers("a word after the flags is refused too",
			test.ft({"service", "--pattern", "x", "extra"}), 1, "'extra'");
	}

	const testGroup GROUP("unit", {{"stray arguments", refused}});
}
