// What codeloop says that is easily taken for something else: a run without tests for one that failed them, and a task
// that begins with a hyphen for an option.
#include "loopHome.h"

namespace {
	void noTestsAreNoFailure(testCase& test) {
		const loopHome home(test);
		home.plays({Json::object()});
		const programAnswer run = home.run({"--no-sandbox"});
		test.same("the transcript tells of tests only when they ran",
			text::join(" ", loopHome::eventsIn(home.transcriptOf(run))), "start send end");
	}

	void aTaskWithAHyphen(testCase& test) {
		const loopHome home(test);
		const std::string task = "- fix a\n- fix b";
		home.plays({Json::object()});
		test.answers("a task taken for an option is told how to be given", home.run({"--no-sandbox"}, task), 2,
			"a task that begins with - goes after --");
		test.answers("the help says it too", home.run({}, "--help"), 0, "codeloop [options] -- \"<task>\"");
		test.same("and so it is done", home.run({"--no-sandbox", "--"}, task).exit, 0);
		test.same("as it was given", home.messages(), Strings{task});
	}

	const testGroup GROUP("codeloop", {{"no tests are no failure", noTestsAreNoFailure},
		{"a task with a hyphen", aTaskWithAHyphen}});
}
