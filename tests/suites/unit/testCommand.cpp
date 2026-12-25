// ft test: the verdict and failures it reads from each test runner's output, how it adds up runs, and what it runs.
#include "files.h"
#include "process.h"
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"

namespace {
	// The answer of ft test to a runner that prints this text and ends with the exit code.
	programAnswer testOf(testCase& test, const std::string& output, int exit) {
		test.write("printed.txt", output);
		return test.ft({"test", "sh", "-c", "cat printed.txt; exit " + std::to_string(exit)});
	}

	std::string houseOutput() {
		std::string output = "running unit\n";
		for(int number = 1; number <= 40; number++) output += "ok " + std::to_string(number) + "\n";
		return output + "FAIL [unit] adds numbers\n     expected 3, got 2\nFAIL [unit] parses dates\n     no date in \"x\"\n"
			"\n38 passed, 2 failed\n";
	}

	void houseHarness(testCase& test) {
		const programAnswer run = testOf(test, houseOutput(), 1);
		test.check("test opens with one verdict sentence for the house harness", run.exit == 2
			&& regex::matches("~^38 passed, 2 failed in \\d+\\.\\ds$~", run.verdict()), run.all());
		test.check("test lists only the failures, with their messages", run.says("[unit] adds numbers")
			&& run.says("expected 3, got 2") && !run.says("ok 12") && !run.says("running unit"), run.output);
		const programAnswer filtered = test.ft({"test", "--filter", "dates", "sh", "-c", "cat printed.txt; exit 1"});
		test.check("test has no filter of its own; the shared output filter sifts its lines", filtered.exit == 1,
			filtered.all());
		const recordedCall record = recordedCall::of(test, {"test", "sh", "-c", "cat printed.txt; exit 1"});
		test.check("test records one data row per failure, name then message, and the verdict as a label",
			record.data == "[unit] adds numbers\texpected 3, got 2\n[unit] parses dates\tno date in \"x\"\n"
			&& text::startsWith(record.output, "38 passed"), record.printed);
		const programAnswer errors = test.ft({"test", "sh", "-c",
			"echo 'FAIL: serves tools — got 25' >&2; echo 'ftmcp: 9 passed, 1 failed'; exit 1"});
		test.check("test reads FAIL: name — detail lines from stderr", text::startsWith(errors.output, "9 passed, 1 failed")
			&& errors.says("serves tools") && errors.says("got 25"), errors.all());
	}

	// What only php itself can show: ft test runs a .php file with it.
	void phpFiles(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("green.php", "<?php\necho \"PASS a\\nPASS b\\nftmcp: 2 passed, 0 failed\\n\";\n");
		const programAnswer green = test.ft({"test", "green.php"});
		test.check("test says all passed and exits 0 for a green suite", green.exit == 0
			&& regex::matches("~^all 2 passed in \\d+\\.\\ds\\n$~", green.output), green.all());
		test.write("crash.php", "<?php\necho \"PASS one\\n\";\nundefined_function_for_ft_test();\n");
		const programAnswer crashed = test.ft({"test", "crash.php"});
		test.check("test says a suite crashed before finishing, with the fatal line", crashed.exit == 2
			&& text::startsWith(crashed.output, "crashed before finishing: ") && crashed.says("undefined_function_for_ft_test"),
			crashed.all());
	}

	void phpunit(testCase& test) {
		const programAnswer run = testOf(test, "PHPUnit 10.5.0 by Sebastian Bergmann and contributors.\n\n..F.E.S\n\n"
			"There was 1 error:\n\n1) CartTest::testTotal\nTypeError: total(): Argument #1 must be of type array\n\n"
			"/app/tests/CartTest.php:12\n\n--\n\nThere was 1 failure:\n\n1) CartTest::testDiscount\n"
			"Failed asserting that 90 matches expected 80.\n\n/app/tests/CartTest.php:20\n\nFAILURES!\n"
			"Tests: 7, Assertions: 9, Errors: 1, Failures: 1, Skipped: 1.\n", 1);
		test.check("test reads a PHPUnit summary and its failures and errors",
			text::startsWith(run.output, "4 passed, 2 failed, 1 skipped in") && run.says("CartTest::testTotal")
			&& run.says("matches expected 80"), run.all());
	}

	void tap(testCase& test) {
		const programAnswer run = testOf(test, "TAP version 13\nok 1 - adds\nnot ok 2 - subtracts\n  ---\n"
			"  duration_ms: 1.2\n  error: |-\n    Expected values to be strictly equal\n  expected: 3\n  actual: 2\n"
			"  stack: |-\n    at x (file.js:3)\n  ...\nok 3 - skipped one # SKIP\n1..3\n", 0);
		test.check("test reads TAP: counts, skips and a failure with its YAML message",
			text::startsWith(run.output, "1 passed, 1 failed, 1 skipped in") && run.says("subtracts")
			&& run.says("strictly equal") && !run.says("duration_ms") && !run.says("file.js"), run.all());
		const programAnswer cancelled = testOf(test,
			"TAP version 13\nok 1 - a\nnot ok 2 - slow\n1..2\n# pass 1\n# fail 0\n# cancelled 1\n", 1);
		test.check("test counts a cancelled TAP test as failed", text::startsWith(cancelled.output, "1 passed, 1 failed in"),
			cancelled.output);
	}

	void jest(testCase& test) {
		const programAnswer run = testOf(test, " FAIL  src/sum.test.js\n  ● sum › adds two numbers\n\n"
			"    expect(received).toBe(expected)\n\n    Expected: 3\n    Received: 4\n\n"
			"      at Object.<anonymous> (src/sum.test.js:4:20)\n\nTest Suites: 1 failed, 1 total\n"
			"Tests:       1 failed, 5 passed, 6 total\nTime:        1.2 s\n", 1);
		test.check("test reads a jest summary and its failure messages", text::startsWith(run.output, "5 passed, 1 failed in")
			&& run.says("adds two numbers") && run.says("Received: 4") && !run.says("Object.<anonymous>"), run.all());

		const std::string unloadable = " FAIL  ./a.test.js\n  ● Test suite failed to run\n\n    Cannot find module 'x'\n\n"
			" FAIL  ./b.test.js\n  ● Test suite failed to run\n\n    SyntaxError: Unexpected token\n\n";
		const programAnswer twice = testOf(test, unloadable + " PASS  ./c.test.js\nSummary of all failing tests\n"
			+ unloadable + "\nTest Suites: 2 failed, 1 passed, 3 total\nTests:       4 passed, 4 total\n", 1);
		test.check("test lists each jest file that cannot load once", text::startsWith(twice.output, "4 passed, 2 failed in")
			&& text::countOf(twice.output, "✗ ") == 2 && twice.says("Cannot find module") && twice.says("Unexpected token")
			&& !twice.says("FAIL"), twice.output);
		const programAnswer warned = testOf(test,
			"● Validation Warning:\n\n  Unknown option\n\nTests:       4 passed, 4 total\n", 0);
		test.check("a warning of jest is no failure", warned.exit == 0 && text::startsWith(warned.output, "all 4 passed"),
			warned.output);
	}

	void vitest(testCase& test) {
		const programAnswer run = testOf(test, " ❯ src/a.test.ts (3 tests | 1 failed)\n\n⎯⎯ Failed Tests 1 ⎯⎯\n\n"
			" FAIL  src/a.test.ts > math > divides\nAssertionError: expected 2 to be 3\n\n⎯⎯[1/1]⎯\n\n"
			" Test Files  1 failed (1)\n      Tests  1 failed | 2 passed (3)\n", 1);
		test.check("test reads a vitest summary and its failures", text::startsWith(run.output, "2 passed, 1 failed in")
			&& run.says("math > divides") && run.says("expected 2 to be 3"), run.all());
	}

	void mocha(testCase& test) {
		const programAnswer run = testOf(test, "  parser\n    ok reads\n\n  3 passing (12ms)\n  1 failing\n\n  1) parser\n"
			"       rejects junk:\n     Error: no junk allowed\n      at Context.<anonymous> (test/p.js:9:11)\n", 1);
		test.check("test reads a mocha summary and its failures", text::startsWith(run.output, "3 passed, 1 failed in")
			&& run.says("no junk allowed"), run.all());

		const std::string nested = "  1 passing (5ms)\n  2 failing\n\n  1) Cart\n       total()\n         adds tax:\n\n"
			"      AssertionError: expected 10 to equal 11\n\n  2) Cart\n       remove()\n         empties:\n\n"
			"      AssertionError: expected 1 to equal 0\n";
		const programAnswer named = testOf(test, nested, 2);
		test.check("test names a mocha failure by every suite it is in",
			regex::matches("~✗ Cart total\\(\\) adds tax\\n    AssertionError: expected 10~", named.output)
			&& regex::matches("~✗ Cart remove\\(\\) empties\\n    AssertionError: expected 1~", named.output), named.output);
		const programAnswer both = testOf(test, nested
			+ "\n\n  Lone\n    1) sums\n\n  3 passing (1ms)\n  1 failing\n\n  1) sums:\n     Error: these differ:\n"
			"      1\n", 1);
		test.check("test adds up two mocha runs and lists the failures of both",
			text::startsWith(both.output, "4 passed, 3 failed in") && text::countOf(both.output, "✗ ") == 3
			&& both.says("✗ sums\n    Error: these differ:"), both.output);
	}

	void severalRuns(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> runs = {
			{"the house harness", "FAIL: first thing — broke\n1 passed, 1 failed\n5 passed, 0 failed\n"},
			{"jest", "Tests:       1 failed, 1 passed, 2 total\nTests:       5 passed, 5 total\n"},
			{"TAP", "1..2\nok 1 - a\nnot ok 2 - b\n# pass 1\n# fail 1\n1..5\nok 1\nok 2\nok 3\nok 4\nok 5\n"
				"# pass 5\n# fail 0\n"},
			{"node", "ℹ pass 1\nℹ fail 1\n\n✖ failing tests:\n\ntest at a.js:1:1\n✖ b (1ms)\n  broke\n✔ c (1ms)\n"
				"ℹ pass 5\nℹ fail 0\n"},
		};
		for(const auto& [format, output] : runs) {
			const programAnswer run = testOf(test, output, 0);
			test.check("test adds up the runs of " + format + ", so an earlier failure counts", run.exit == 2
				&& text::startsWith(run.output, "6 passed, 1 failed in"), run.output);
		}
		const programAnswer total = testOf(test, "a: 2 passed, 0 failed\nb: 3 passed, 0 failed\n5 passed, 0 failed\n", 0);
		test.check("a last line that is the total of the suites is not added to them",
			text::startsWith(total.output, "all 5 passed in"), total.output);
		const programAnswer uncounted = testOf(test, "FAIL: odd one\n5 passed, 0 failed\n", 0);
		test.check("a failure that no summary counts still fails the run", uncounted.exit == 2
			&& text::startsWith(uncounted.output, "5 passed, 1 failed in"), uncounted.output);
		const programAnswer crashed = testOf(test, "5 passed, 0 failed\nPHP Fatal error:  Uncaught Error: nothing() in "
			"a.php:2\nStack trace:\n#0 {main}\n", 255);
		test.check("test shows why a run crashed after its summary", crashed.exit == 2
			&& crashed.says("but the run exited 255") && crashed.says("Uncaught Error: nothing() in a.php:2\nStack trace:"),
			crashed.output);
	}

	void programs(testCase& test) {
		test.write("proj/bin/run.sh", "#!/bin/sh\necho '3 passed, 0 failed'\n", 0755);
		const std::vector<std::pair<std::string, std::string>> places = {{"proj", "bin/run.sh"},
			{test.pathOf("proj/bin"), "./run.sh"}};
		for(const auto& [folder, program] : places) {
			const programAnswer run = test.ft({"test", "--dir", folder, program});
			test.check("test finds " + program + " in the folder it runs in", run.exit == 0
				&& text::startsWith(run.output, "all 3 passed"), run.all());
		}
		const programAnswer none = test.ft({"test", "--dir", test.pathOf("proj"), "./none.sh"}, {.folder = "/"});
		test.check("and says where it looked when there is none", none.exit == 1
			&& none.complains("no program './none.sh' in " + test.pathOf("proj")), none.errors);
		test.write("green.sh", "echo PASS a; echo PASS b; echo 'ftmcp: 2 passed, 0 failed'\n");
		const programAnswer inFolder = test.ft({"test", "--dir", test.folder(), "sh", "green.sh"}, {.folder = "/"});
		test.check("test runs a program with its arguments in dir, without a shell", inFolder.exit == 0
			&& text::startsWith(inFolder.output, "all 2 passed"), inFolder.all());
		const programAnswer unknown = test.ft({"test", "no-such-program-for-ft"});
		test.check("test refuses a program that is not on PATH", unknown.exit == 1
			&& unknown.complains("no-such-program-for-ft"), unknown.errors);
	}

	void endings(testCase& test) {
		const programAnswer odd = test.ft({"test", "sh", "-c", "seq -f 'step %.0f' 30; exit 3"});
		test.check("test answers an unknown format with the exit code and the last 20 lines", odd.exit == 2
			&& text::startsWith(odd.output, "exit 3") && odd.says("step 30") && !odd.says("step 10"), odd.all());
		constexpr double SOON_SECONDS = 20;
		const programAnswer slow = test.ft({"test", "--timeout", "1", "sh", "-c", "echo started; sleep 60"});
		test.check("test stops a suite at the timeout and says so", slow.exit == 2
			&& text::startsWith(slow.output, "timed out after 1s") && slow.seconds < SOON_SECONDS, slow.all());
		const programAnswer killed = test.ft({"test", "sh", "-c", "kill -9 $$"});
		test.check("test gives a killed program the exit code a shell gives it", killed.exit == 2
			&& text::startsWith(killed.output, "exit 137"), killed.all());
	}

	void node(testCase& test) {
		if(process::find("node").empty()) return;
		test.write("t.test.mjs", "import test from 'node:test';\nimport assert from 'node:assert';\n"
			"test('adds', () => { assert.strictEqual(1 + 1, 2); });\n"
			"test('subtracts', () => { assert.strictEqual(3 - 1, 3); });\n");
		const programAnswer run = test.ft({"test", "node", "--test", "t.test.mjs"});
		test.check("test reads node --test output", run.exit == 2 && text::startsWith(run.output, "1 passed, 1 failed in")
			&& run.says("subtracts") && run.says("strictly equal"), run.all());
	}

	const testGroup GROUP("unit", {{"test of the house harness", houseHarness}, {"test of php files", phpFiles},
		{"test of phpunit", phpunit}, {"test of TAP", tap}, {"test of jest", jest}, {"test of vitest", vitest},
		{"test of mocha", mocha}, {"test of several runs", severalRuns}, {"test finds its program", programs},
		{"test of odd endings", endings}, {"test of node", node}});
}
