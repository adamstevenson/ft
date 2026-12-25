// ft batch on several files in one call: each written or refused by itself, edits for some of them only, and --json.
#include "answerWords.h"
#include "batchPayload.h"
#include "testCase.h"

namespace {
	using namespace answerWords;
	using namespace batchPayload;

	void severalFiles(testCase& test) {
		test.write("m1.txt", "keep\nold block\nend\n");
		test.write("m2.txt", "other\nold block\ntail\n");
		const programAnswer both = test.ft({"batch", "m1.txt", "m2.txt"}, {.input = replacing("old block", "new block")});
		test.check("batch applies the same edit to several files", both.exit == 0
			&& test.read("m1.txt") == "keep\nnew block\nend\n" && test.read("m2.txt") == "other\nnew block\ntail\n", both.all());
		test.check("batch names each file it changed", hasAll(both.output, {"m1.txt", "m2.txt"}), both.output);
	}

	void oneFileMisses(testCase& test) {
		test.write("g1.txt", "target\n");
		test.write("g2.txt", "different\n");
		const programAnswer half = test.ft({"batch", "g1.txt", "g2.txt"}, {.input = replacing("target", "CHANGED")});
		test.check("a miss in one file does not block the others", half.exit == 2 && test.read("g1.txt") == "CHANGED\n"
			&& test.read("g2.txt") == "different\n", half.all());
		test.check("the failing file is named", half.says("FAILED g2.txt"), half.output);

		test.write("rrA.txt", "good\n");
		test.write("rrB.txt", "other\n");
		const programAnswer scoped = test.ft({"batch", "rrA.txt", "rrB.txt"},
			{.input = replacing("in rrA.txt", "good", "GOOD") + replacing("in rrB.txt", "absent", "x") + END});
		test.check("a multi-file refusal names the failing file, writes the rest", scoped.exit == 2
			&& scoped.says("FAILED rrB.txt") && test.read("rrA.txt") == "GOOD\n", scoped.all());
	}

	void editsForSomeFiles(testCase& test) {
		test.write("a.php", "<?php\n// imports\noldCall();\n");
		test.write("b.php", "<?php\noldCall();\n");
		const programAnswer scoped = test.ft({"batch", test.pathOf("a.php"), test.pathOf("b.php")},
			{.input = replacing("oldCall();", "newCall();")
			+ replacing("in a.php", "// imports", "// imports\nrequire 'newThing.php';")});
		test.check("a scoped rule applies only to its file", scoped.exit == 0, scoped.errors);
		const std::string first = test.read("a.php");
		const std::string second = test.read("b.php");
		test.check("the unscoped rule reached both files",
			text::contains(first, "newCall();") && text::contains(second, "newCall();"), first + second);
		test.check("the scoped rule reached only a.php", text::contains(first, "require 'newThing.php';")
			&& !text::contains(second, "newThing"), second);

		test.write("src/h.php", "<?php\n$a = 1;\n");
		test.write("main.php", "<?php\n$a = 1;\n");
		const programAnswer path = test.ft({"batch", "src/h.php", "main.php"},
			{.input = replacing("in src/h.php", "$a = 1;", "$a = 2;") + END});
		test.check("a path-qualified filter scopes by trailing path", test.read("src/h.php") == "<?php\n$a = 2;\n"
			&& test.read("main.php") == "<?php\n$a = 1;\n", path.all());
	}

	void editsForAGlob(testCase& test) {
		test.write("one.php", "TAG\n");
		test.write("two.txt", "TAG\n");
		const programAnswer glob = test.ft({"batch", "one.php", "two.txt"},
			{.input = replacing("in *.php", "TAG", "PHPONLY")});
		test.check("a glob scopes by basename", glob.exit == 0 && test.read("one.php") == "PHPONLY\n"
			&& test.read("two.txt") == "TAG\n", glob.all());
		test.write("d1.php", "present\n");
		test.write("d2.php", "absent\n");
		const programAnswer half = test.ft({"batch", "d1.php", "d2.php"}, {.input = replacing("in *.php", "present", "X")});
		test.check("a miss inside the targeted set fails only that file", half.exit == 2 && test.read("d1.php") == "X\n"
			&& test.read("d2.php") == "absent\n", half.all());
		test.write("e1.php", "head\ndrop\n");
		test.write("e2.txt", "head\ndrop\n");
		const programAnswer deleted = test.ft({"batch", "e1.php", "e2.txt"}, {.input = section("delete in *.php", "drop")});
		test.check("delete honours a filter", deleted.exit == 0 && test.read("e1.php") == "head\n"
			&& test.read("e2.txt") == "head\ndrop\n", deleted.all());
	}

	// A typo in a filter must not skip work in silence.
	void filterWithoutFile(testCase& test) {
		const programAnswer answer = checkRefusal(test, "the unmatched filter is named", {.file = "c.txt",
			.content = "keep\n", .payload = replacing("in nosuch.php", "keep", "X"), .exit = 1, .words = "nosuch.php"});
		test.check("a filter matching no file is refused", answer.exit != 0, answer.all());
		test.same("the unmatched filter writes nothing", test.read("c.txt"), "keep\n");
	}

	// The JSON object below the verdict, which ft-mcp reads.
	Json resultOf(const programAnswer& answer) {
		return Json::parse(answer.rows()).value;
	}

	void jsonResult(testCase& test) {
		test.write("j1.txt", "aaa\n");
		test.write("j2.txt", "bbb\n");
		const programAnswer both = test.ft({"batch", "--json", "j1.txt", "j2.txt"},
			{.input = replacing("in j1.txt", "aaa", "AAA") + replacing("in j2.txt", "bbb", "BBB")});
		const Json success = resultOf(both);
		test.check("batch --json emits a success object", both.exit == 0 && success["status"] == Json("success")
			&& success["written"].size() == 2 && success["failed"].isList() && success["failed"].size() == 0, both.all());
		test.check("batch --json wrote both files", test.read("j1.txt") == "AAA\n" && test.read("j2.txt") == "BBB\n");

		test.write("j1.txt", "aaa\n");
		test.write("j2.txt", "zzz\n");
		const programAnswer half = test.ft({"batch", "--json", "j1.txt", "j2.txt"}, {.input = replacing("aaa", "AAA")});
		const Json failure = resultOf(half);
		test.check("batch --json marks failure yet keeps the resolved file", half.exit == 2
			&& failure["status"] == Json("failure") && failure["written"].size() == 1 && failure["failed"].size() == 1
			&& text::contains(failure["failed"].at(0)["file"].textView(), "j2.txt"), half.all());
		test.same("batch --json failure still wrote the resolved file", test.read("j1.txt"), "AAA\n");

		// With the new line numbers the next edit needs no read of the file.
		test.write("ln.txt", "a\nb\nc\n");
		const programAnswer numbered = test.ft({"batch", "--json", "--diff", "ln.txt"}, {.input = replacing("b", "BEE")});
		test.check("batch --json diff carries new line numbers",
			text::contains(resultOf(numbered)["diff"].text(), "+   2| BEE"), numbered.all());
	}

	const testGroup GROUP("unit", {{"batch on several files", severalFiles},
		{"batch that misses in one file", oneFileMisses}, {"batch edits for some files", editsForSomeFiles},
		{"batch edits for a glob", editsForAGlob},
		{"batch with a filter that names no file", filterWithoutFile}, {"batch as JSON", jsonResult}});
}
