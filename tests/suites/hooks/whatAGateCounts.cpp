// ft-hook's cleanCodeGate: how much it says of many findings, and what it takes for one file.
#include "files.h"
#include "hookChecks.h"

namespace {
	const Strings LINT = {"cleanCodeLint"};
	const Strings GATE = {"cleanCodeGate"};

	void manyFindings(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		std::string lines = "<?php\n";
		for(int number = 0; number < 5000; number++) lines += "    $line" + std::to_string(number) + " = 1;\n";
		test.write("project/big.php", lines);
		const std::string file = checks.projectFolder() + "/big.php";
		checks.says("the linter lists some and counts the rest", LINT,
			checks.projectEdit(Json::object({{file, hookChecks::replacing("x", lines)}}), "many"),
			"$line11 = 1;\n- and 4988 more\n");
		for(const std::string time : {"first", "second"}) {
			const std::string reason = checks.answerTo(GATE, checks.turnEnd("many"))["reason"].text();
			test.check("so does the gate the " + time + " time",
				text::contains(reason, "$line11 = 1;\n- and 4988 more\n") && !text::contains(reason, "$line12 "),
				text::part(reason, 0, 3000));
		}
	}

	void oneFileByTwoNames(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		const std::string file = checks.projectFolder() + "/two.php";
		test.write("project/two.php", "<?php\n$b1 = 1;\n");
		test.makeFolder("project/lib");
		test.check("a link to the project", files::makeLink(checks.projectFolder(), test.pathOf("linked")));
		const Json ops = hookChecks::replacing("q", "$b1 = 1;");
		const Strings names = {"two.php", "./two.php", "lib/../two.php", file, test.pathOf("linked/two.php")};
		for(const std::string& name : names) {
			const Json input = Json::object({{"base", checks.projectFolder()}, {name, ops}});
			checks.answerTo(LINT, checks.projectEdit(input, "names"));
		}
		test.same("it is counted once", checks.lintState("names")["touched"], Json::object({{file, 5}}));
		checks.reviewerSays(hookChecks::verdict("BLOCK"));
		checks.isQuiet("and stays a small edit of one file", GATE, checks.turnEnd("names"));
		test.same("that nobody reviews", checks.prompt(), "");
	}

	const testGroup GROUP("hooks", {{"many findings", manyFindings}, {"one file by two names", oneFileByTwoNames}});
}
