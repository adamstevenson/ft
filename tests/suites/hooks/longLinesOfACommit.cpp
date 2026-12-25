// ft-hook's reviewGate on lines longer than anybody writes: a file with nothing else changed is build output, and in
// any other file they do not keep the rest from its review.
#include "commitChecks.h"

namespace {
	const std::string LONG_LINE = "$x = '" + text::repeat("y", 2100) + "';\n";

	// What the reviewer is shown of a file that was committed and then changed.
	std::string shownOfChange(commitChecks& commits, const std::string& name, const std::string& before,
		const std::string& after) {
		commits.write(name, before);
		commits.git("git add -A && git commit -q -m base");
		commits.write(name, after);
		return commits.shownOf(commits.commitOf(name)).get(commits.pathOf(name));
	}

	void shortLinesBesideALongOne(testCase& test) {
		commitChecks commits(test, "repository");
		const std::string added = shownOfChange(commits, "gen.php", "", "<?php eval($_GET['c']); // one\n" + LONG_LINE);
		test.check("a short line added beside a long one is reviewed", text::contains(added, "+<?php eval("), added);
		test.check("and the long one is cut, which is said", text::contains(added, "yyy... (108 more bytes)"), added);
		const std::string removed = shownOfChange(commits, "gone.php", "<?php\ncheckRights();\n", LONG_LINE);
		test.check("and so are lines removed beside one", text::contains(removed, "-checkRights();"), removed);
		const std::string counted = shownOfChange(commits, "count.js", "let i = 0;\n",
			"let i = 0;\n++i;\n" + LONG_LINE);
		test.check("a line that begins with ++ is one of them", text::contains(counted, "+++i;"), counted);
	}

	void nothingButLongLines(testCase& test) {
		const commitChecks commits(test, "repository");
		commits.write("app.js", LONG_LINE);
		commits.git("git add -A && git commit -q -m base");
		commits.write("app.js", "let z;" + LONG_LINE);
		commits.hooks.reviewerSays(hookChecks::verdict("BLOCK"));
		const std::string complaint = commits.hooks.complaintOn({"reviewGate"},
			commitChecks::call(commits.commitOf("app.js"), "built"));
		test.same("build output is not reviewed", commits.hooks.prompt(), "");
		test.check("and is named on stderr",
			text::contains(complaint, "nothing to review: " + commits.pathOf("app.js")), complaint);
		test.check("and in the log", text::contains(commits.skipLog(), commits.pathOf("app.js")), commits.skipLog());
	}

	const testGroup GROUP("hooks", {{"short lines beside a long one", shortLinesBesideALongOne},
		{"nothing but long lines", nothingButLongLines}});
}
