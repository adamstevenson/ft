// ft test on the output of several runners, of suites that are alike, and of a run that failed after its tests; and
// what it says of a file it cannot run.
#include "testCase.h"

namespace {
	const std::string PHPUNIT = "PHPUnit 10.5.0 by Sebastian Bergmann and contributors.\n\n.....  5 / 5 (100%)\n\n"
		"Time: 00:00.010, Memory: 8.00 MB\n\nOK (5 tests, 9 assertions)\n";
	const std::string JEST = " FAIL  src/cart.test.js\n  ● cart › adds the tax\n\n    Expected: 3\n    Received: 4\n\n"
		"Test Suites: 1 failed, 1 total\nTests:       1 failed, 2 passed, 3 total\nTime:        1.2 s\n";
	const std::string MOCHA = "  cart\n    1) empties\n\n  3 passing (12ms)\n  1 failing\n\n  1) cart\n       empties:\n"
		"     Error: still full\n";
	const std::string TAP = "TAP version 13\nok 1 - adds\nnot ok 2 - subtracts\n1..2\n# pass 1\n# fail 1\n";
	const std::string NODE = "✔ adds (1ms)\n✖ divides (2ms)\nℹ tests 2\nℹ pass 1\nℹ fail 1\n\n✖ failing tests:\n\n"
		"test at a.js:1:1\n✖ divides (2ms)\n  by zero\n";

	programAnswer testOf(testCase& test, const std::string& output, int exit) {
		test.write("printed.txt", output);
		return test.ft({"test", "sh", "-c", "cat printed.txt; exit " + std::to_string(exit)});
	}

	void addsUp(testCase& test, const std::string& runners, const std::string& output, const std::string& verdict,
			const Strings& failures) {
		const programAnswer run = testOf(test, output, 0);
		test.check(runners + " are added up", run.exit == 2 && text::startsWith(run.output, verdict + " in"), run.all());
		test.same("with each failure of " + runners + " once", text::countOf(run.output, "✗ "), std::ssize(failures));
		for(const std::string& failure : failures) test.check(failure + " is listed", run.says(failure), run.output);
	}

	void severalRunners(testCase& test) {
		addsUp(test, "PHPUnit and jest", PHPUNIT + JEST, "7 passed, 1 failed", {"cart › adds the tax"});
		addsUp(test, "jest and PHPUnit", JEST + PHPUNIT, "7 passed, 1 failed", {"cart › adds the tax"});
		addsUp(test, "mocha and TAP", MOCHA + TAP, "4 passed, 2 failed", {"cart empties", "subtracts"});
		addsUp(test, "PHPUnit and mocha", PHPUNIT + MOCHA, "8 passed, 1 failed", {"cart empties"});
		addsUp(test, "node and jest", NODE + JEST, "3 passed, 2 failed", {"✗ divides", "cart › adds the tax"});
		addsUp(test, "PHPUnit, jest and PHPUnit", PHPUNIT + JEST + PHPUNIT, "12 passed, 1 failed", {"cart › adds the tax"});
		const programAnswer green = testOf(test, PHPUNIT + "ok 1 - adds\n1..1\n", 0);
		test.check("two that pass are green together", green.exit == 0 && text::startsWith(green.output, "all 6 passed"),
			green.all());
	}

	void failuresBesideARunner(testCase& test) {
		const std::string green = "PASS a.test.js\nTests:       1 passed, 1 total\n";
		addsUp(test, "a failed suite of the house and jest", "FAIL: z — boo\nunit: 4 passed, 1 failed\n" + green,
			"5 passed, 1 failed", {"z"});
		addsUp(test, "one after two runners", PHPUNIT + JEST + "FAIL: z — boo\nunit: 4 passed, 2 failed\n",
			"11 passed, 3 failed", {"cart › adds the tax", "z"});
		const programAnswer total = testOf(test, JEST + "Results: 2 passed, 1 failed\n", 0);
		test.check("a line without a name that has the runner's own counts is its total", text::startsWith(total.output,
			"2 passed, 1 failed in"), total.output);
		addsUp(test, "a named suite with the runner's own counts", JEST + "FAIL: z — boo\nunit: 2 passed, 1 failed\n",
			"4 passed, 2 failed", {"cart › adds the tax", "z"});
		addsUp(test, "a total over a runner and suites", "Tests:       2 passed, 2 total\nFAIL: z — boo\n"
			"unit: 3 passed, 1 failed\nTotal: 5 passed, 1 failed\n", "5 passed, 1 failed", {"z"});
		const programAnswer titles = testOf(test, "✔ prints 1 passed, 1 failed (1ms)\nℹ pass 1\nℹ fail 0\n"
			"ok 1 - prints 1 passed, 1 failed\n1..1\n", 0);
		test.check("the title of a test is no summary", titles.exit == 0
			&& text::startsWith(titles.output, "all 2 passed in"), titles.output);
	}

	// Summaries that no format reads beside one that is read, in a run that exits with 0.
	void failuresNotCounted(testCase& test) {
		const std::string jest = "Tests:       2 passed, 2 total\n";
		for(const std::string line : {"===== 1 failed, 3 passed in 0.12s =====", "--- FAIL: TestA (0.00s)", "FAIL",
			"FAIL\texample.com/cart\t0.01s", "Test Suites: 1 failed, 1 passed, 2 total",
			"  unit: 3 passed, 1 failed", "✗ unit: 3 passed, 1 failed", "FAILED (failures=1, errors=2)", "1 failed",
			"Tests run: 3, Failures: 1, Errors: 0, Time elapsed: 0.1 s", "3 examples, 2 failures",
			"test result: FAILED. 1 passed; 1 failed; 0 ignored", "unit: 3 passed, 0 failed, 2 errors"}) {
			const programAnswer run = testOf(test, jest + line + "\n", 0);
			test.check("not all passed with " + line, run.exit == 2 && text::startsWith(run.output, "2 passed in")
				&& run.says("but a line tells of failures that are not counted: " + text::trim(line)), run.all());
		}
		const programAnswer files = testOf(test,
			" Test Files  1 failed | 1 passed (2)\n      Tests  2 passed (2)\n", 0);
		test.check("nor when a file of vitest failed", files.exit == 2 && !files.says("all 2"), files.all());
		const programAnswer errors = testOf(test, "unit: 5 passed, 0 failed, 2 errors\n", 0);
		test.check("nor when a suite of the house has errors", errors.exit == 2 && !errors.says("all 5"), errors.all());
		for(const std::string line : {"✓ says 1 failed, 2 passed", "ok 3 - 1 failed", "PASS 2 errors",
			"upload: 2 errors", "[warn] the login failed", "[ERROR] 2 errors", "[info] import: 2 errors", "retry 1 failed, trying again",
			"0 failed, 3 passed in 0.12s", "import: 5 rows, 2 errors",
			"Failures: 0, Errors: 0, Tests: 2", "5 passed, 2 xfailed in 0.1s", "FAILED to connect, trying again"}) {
			const programAnswer run = testOf(test, jest + line + "\n", 0);
			test.check("all passed with " + line, run.exit == 0 && text::startsWith(run.output, "all 2 passed in"),
				run.all());
		}
	}

	// The closing lines of runners that no format reads, first those of a run that passed.
	struct runnerLines {
		std::string runner;
		std::string passing;
		std::string failing;
		// The line of the failing run that is quoted.
		std::string quoted;
	};

	const std::vector<runnerLines> OTHER_RUNNERS = {
		{"Maven", "[INFO] Results:\n[INFO] Tests run: 3, Failures: 0, Errors: 0, Skipped: 0\n[INFO] BUILD SUCCESS",
			"[ERROR] Tests run: 3, Failures: 1, Errors: 0, Skipped: 0, Time elapsed: 0.05 s <<< FAILURE! -- in a.CartTest\n"
			"[ERROR] Failures:\n[ERROR]   CartTest.adds:9 expected: <3> but was: <4>\n[INFO]",
			"[ERROR] Tests run: 3, Failures: 1, Errors: 0, Skipped: 0, Time elapsed"},
		{"Maven told to go on", "[WARNING] Tests run: 3, Failures: 0, Errors: 0, Skipped: 1",
			"[WARNING] Tests run: 3, Failures: 0, Errors: 2, Skipped: 0", "[WARNING] Tests run: 3, Failures: 0, Errors: 2"},
		{"dotnet test", "Passed!  - Failed:     0, Passed:     3, Skipped:     0, Total:     3, Duration: 5 ms - t.dll (net8.0)",
			"Failed!  - Failed:     1, Passed:     2, Skipped:     0, Total:     3, Duration: 5 ms - t.dll (net8.0)", "Failed!  - "},
		{"an older dotnet test", "Test Run Successful.\nTotal tests: 3\n     Passed: 3",
			"Test Run Failed.\nTotal tests: 3\n     Passed: 2\n     Failed: 1", "Test Run Failed."},
		{"GoogleTest", "[==========] 2 tests from 1 test suite ran. (0 ms total)\n[  PASSED  ] 2 tests.\n\n"
			"  YOU HAVE 1 DISABLED TEST\n", "[  PASSED  ] 1 test.\n[  FAILED  ] 1 test, listed below:\n[  FAILED  ] Cart.Empties\n\n"
			" 1 FAILED TEST\n", "[  FAILED  ] 1 test, listed below:"},
		{"the last line of GoogleTest", "", " 2 FAILED TESTS", "2 FAILED TESTS"},
		{"CTest", "100% tests passed, 0 tests failed out of 2\n\nTotal Test time (real) =   0.01 sec",
			"50% tests passed, 1 tests failed out of 2\n\nThe following tests FAILED:\n\t  2 - empties (Failed)",
			"50% tests passed, 1 tests failed out of 2"},
		{"prove", "All tests successful.\nFiles=1, Tests=1,  1 wallclock secs ( 0.03 usr +  0.00 sys =  0.03 CPU)\nResult: PASS",
			"Result: FAIL", "Result: FAIL"},
		{"Swift", "\t Executed 3 tests, with 0 failures (0 unexpected) in 0.002 (0.003) seconds",
			"\t Executed 3 tests, with 1 failure (0 unexpected) in 0.002 (0.003) seconds", "Executed 3 tests, with 1 failure"},
		{"Swift with skipped tests", "Executed 3 tests, with 1 test skipped and 0 failures (0 unexpected) in 0.002 seconds",
			"Executed 3 tests, with 1 test skipped and 2 failures (0 unexpected) in 0.002 seconds", "Executed 3 tests, with 1 test"},
		{"Deno", "ok | 3 passed | 0 failed (12ms)", "FAILED | 2 passed | 1 failed (12ms)", "FAILED | 2 passed"},
		{"RSpec", "3 examples, 0 failures, 1 pending", "0 examples, 0 failures, 1 error occurred outside of examples",
			"0 examples, 0 failures, 1 error occurred"},
		{"pytest", "============ 3 passed, 1 warning in 0.12s ============",
			"========= 1 failed, 2 passed in 61.02s (0:01:01) =========", "========= 1 failed"},
		{"Go", "--- PASS: TestA (0.00s)\nPASS\nok  \texample.com/cart\t0.01s",
			"--- FAIL: TestA (0.00s)\n    cart_test.go:9: got 3\nFAIL", "--- FAIL: TestA"},
		{"Cargo", "test cart::adds ... ok\n\ntest result: ok. 1 passed; 0 failed; 0 ignored; 0 measured; 0 filtered out",
			"test result: FAILED. 0 passed; 1 failed; 0 ignored; 0 measured; 0 filtered out", "test result: FAILED"},
		{"unittest", "Ran 1 test in 0.000s\n\nOK", "Ran 2 tests in 0.001s\n\nFAILED (failures=1)", "FAILED (failures=1)"},
	};

	void otherRunners(testCase& test) {
		const std::string jest = "Tests:       2 passed, 2 total\n";
		for(const runnerLines& each : OTHER_RUNNERS) {
			const programAnswer green = testOf(test, jest + each.passing + "\n", 0);
			test.check("all passed when " + each.runner + " says so", green.exit == 0
				&& text::startsWith(green.output, "all 2 passed in"), green.all());
			const programAnswer red = testOf(test, jest + each.failing + "\n", 0);
			test.check("not when a failure of " + each.runner + " stands there", red.exit == 2
				&& red.says("but a line tells of failures that are not counted: " + each.quoted), red.all());
		}
	}

	void printedByTests(testCase& test) {
		const std::string end = "Test Suites: 1 passed, 1 total\nTests:       2 passed, 2 total\nTime:        0.4 s\n";
		const std::string handle = "\nJest has detected the following 1 open handle potentially keeping Jest from exiting:\n\n"
			"  ●  TCPSERVERWRAP\n\n      1 | s.listen(0)\n        |   ^\n\n      at Object.listen (a.test.js:3:86)\n\n";
		const std::string console = "PASS ./a.test.js\n  ● Console\n\n    console.log\n      5 passed, 2 failed\n\n"
			"      ● left open\n      at Object.log (a.test.js:2:86)\n\n    console.warn\n      2 errors\n\n";
		const std::string verbose = "  console.error\n    1 failed\n\n      at Object.error (a.test.js:3:35)\n\n"
			"PASS ./a.test.js\n  2 errors\n    ○ skipped later\n    when 1 failed\n      ✓ adds (37 ms)\n\n";
		const std::string mocha = "\n  2 errors\n    ✔ adds\n    1 failed\n      ✔ empties\n\n\n  2 passing (4ms)\n";
		const std::string vitest = "stdout | a.test.ts > adds\n5 passed, 2 failed\n\n ✓ a.test.ts (2 tests) 3ms\n\n"
			" Test Files  1 passed (1)\n      Tests  2 passed (2)\n";
		for(const std::string& output : {console + end, verbose + end, end + handle, mocha, vitest}) {
			const programAnswer run = testOf(test, output, 0);
			test.check("what a test prints is no failure: " + output, run.exit == 0
				&& text::startsWith(run.output, "all 2 passed in"), run.all());
		}
		const std::string later = "FAIL ./b.test.js\n  ● cart › adds the tax\n\n    Expected: 3\n\n"
			"Tests:       1 failed, 1 total\n";
		addsUp(test, "a run after console blocks", console + later, "0 passed, 1 failed", {"cart › adds the tax"});
		addsUp(test, "a run after open handles", end + handle + later, "2 passed, 1 failed", {"cart › adds the tax"});
		for(const std::string failed : {"  1 failed\n    [chromium] › a.spec.ts:3:1 › adds\n  2 passed (3.0s)",
			"  1 failed\n    ✓ adds\n    ✕ empties", "  cart: 3 passed, 1 failed\n    ✓ adds", "1 failed\n  ✓ adds",
			"  2 errors\n  ✓ adds"}) {
			const programAnswer run = testOf(test, end + failed + "\n", 0);
			test.check("no title of passed tests: " + failed, run.exit == 2 && !run.says("all 2"), run.all());
		}
	}

	void failureAfterTheTests(testCase& test) {
		const programAnswer run = testOf(test, "OK (5 tests, 9 assertions)\nsrc/cart.php:9 has no return type\n", 1);
		test.check("a run that fails after its tests shows the end of its output", run.exit == 2
			&& run.says("the run exited 1") && run.says("the last 20 lines:")
			&& run.says("src/cart.php:9 has no return type"), run.all());
	}

	void alikeSuites(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> outputs = {
			{"cart: 5 passed, 0 failed\nprices: 5 passed, 0 failed\n", "all 10 passed"},
			{"cart: 5 passed, 1 failed\nFAIL: one\nprices: 5 passed, 1 failed\nFAIL: two\n", "10 passed, 2 failed"},
			{"5 passed, 1 failed\nFAIL: one\n5 passed, 1 failed\nFAIL: two\n", "10 passed, 2 failed"},
			{"cart: 5 passed, 0 failed\nTotal: 5 passed, 0 failed\n", "all 5 passed"},
			{"cart: 5 passed, 0 failed\nResults: 5 passed, 0 failed\n", "all 5 passed"},
			{"FAIL: one\ncart: 5 passed, 1 failed\n1 suite: 5 passed, 1 failed\n", "5 passed, 1 failed"},
			{"unit tests: 5 passed, 0 failed\nother tests: 5 passed, 0 failed\n", "all 10 passed"},
			{"cart: 5 passed, 0 failed\n5 passed, 0 failed\n", "all 5 passed"},
			{"cart: 5 passed, 1 failed\nFAIL: one\nall suites: 5 passed, 1 failed\n", "5 passed, 1 failed"},
			{"a: 1 passed, 1 failed\nFAIL: x — a\nb: 1 passed, 0 failed\nFAIL: y — b\nc: 2 passed, 1 failed\n",
				"4 passed, 2 failed"},
			{"a: 2 passed, 0 failed\nb: 3 passed, 0 failed\nc: 5 passed, 0 failed\n", "all 10 passed"},
			{"a: 1 passed, 0 failed\nb: 2 passed, 0 failed\nSubtotal: 3 passed, 0 failed\nc: 3 passed, 0 failed\n"
				"Subtotal: 3 passed, 0 failed\nTotal: 6 passed, 0 failed\n", "all 6 passed"},
			{"Total: 5 passed, 0 failed\na: 2 passed, 0 failed\nb: 3 passed, 0 failed\n", "all 5 passed"},
			{"3 passed, 1 failed\n3 passed, 1 failed\n3 passed, 1 failed\n", "9 passed, 3 failed"},
			{"unit: 2 passed, 0 failed\nother: 3 passed, 1 failed\n2 suites, 6 tests, 5 passed, 1 failed\n",
				"5 passed, 1 failed"},
			{"unit: 1,234 passed, 0 failed\n", "all 1234 passed"},
			{"all unit tests: 5 passed, 1 failed\nall web tests: 5 passed, 1 failed\n", "10 passed, 2 failed"},
			{"a: 5 passed, 1 failed\nall 2 suites: 5 passed, 1 failed\n", "5 passed, 1 failed"},
			{"1..2 of the pages\nok 1 - a\n5 passed, 0 failed\n", "all 5 passed"},
		};
		for(const auto& [output, verdict] : outputs) {
			const programAnswer run = testOf(test, output, 0);
			test.check(verdict + " for " + output, text::startsWith(run.output, verdict + " in"), run.output);
		}
	}

	void filesThatAreNoProgram(testCase& test) {
		test.write("app.py", "print('1 passed, 0 failed')\n");
		test.makeFolder("folder");
		const std::string path = test.pathOf("app.py");
		for(const std::string& given : Strings{path, "./app.py"}) {
			test.answers(given + " is said to need its program", test.ft({"test", given}), 1,
				given + " is no .php test file and cannot be run itself; name the program that runs it, as in "
				"command=[\"python3\",\"" + given + "\"]");
		}
		test.answers("a path that is not there is no program missing on PATH", test.ft({"test", test.pathOf("none.py")}), 1,
			"no test file or program " + test.pathOf("none.py"));
		test.answers("a folder is named as one", test.ft({"test", "./folder"}), 1, "./folder is a folder");
	}

	const testGroup GROUP("unit", {{"several runners in one output", severalRunners},
		{"failures beside a runner", failuresBesideARunner}, {"failures not counted", failuresNotCounted},
		{"other runners that passed and failed", otherRunners}, {"what the tests print", printedByTests},
		{"a run that fails after its tests", failureAfterTheTests}, {"suites with equal counts", alikeSuites},
		{"test files that are no program", filesThatAreNoProgram}});
}
