// ft env keeps each variable on a line of its own, whatever its value holds.
#include "files.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	startedProgram sleepingWith(const Strings& environment) {
		startedProgram started({"/bin/sleep", "60"}, {.environment = environment});
		const std::string shown = "/proc/" + started.pidText() + "/cmdline";
		waitFor([&shown]() { return text::startsWith(files::read(shown).value_or(""), "/bin/sleep"); });
		return started;
	}

	void listed(testCase& test) {
		const startedProgram program = sleepingWith({"A=1", "MULTI=first\nFAKE=injected", "TABBED=x\ty"});
		const programAnswer text = test.ft({"env", "--pid", program.pidText()});
		test.check("a line break in a value is shown as \\n", text.says("3 variables")
			&& text.rows() == "A=1\nMULTI=first\\nFAKE=injected\nTABBED=x\ty\n", text.all());
		const Json record = test.ft({"--records", "env", "--pid", program.pidText()}).json();
		test.same("a record is one line of two fields", record["data"],
			"A\t1\nMULTI\tfirst\\nFAKE=injected\nTABBED\tx\\ty\n");
	}

	void compared(testCase& test) {
		const startedProgram one = sleepingWith({"BOTH=a\nb", "ONLY=c\nd"});
		const startedProgram other = sleepingWith({"BOTH=a\ne"});
		const programAnswer run = test.ft({"env", "--pid", one.pidText(), "--compare", other.pidText()});
		test.check("and in a comparison", run.rows() == "~ BOTH=a\\nb → a\\ne\n- ONLY=c\\nd\n", run.all());
	}

	const testGroup GROUP("unit", {{"env of a value with lines", listed},
		{"env comparison of values with lines", compared}});
}
