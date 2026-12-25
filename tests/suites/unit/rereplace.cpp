// ft rereplace, by pattern, and ft setlines, by line number.
#include "answerWords.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	void patterns(testCase& test) {
		test.write("re.php", "$a = getName();\n$b = getAge();\n");
		const programAnswer answer = test.ft({"rereplace", "get([A-Z]\\w+)", "fetch$1", "re.php"});
		test.same("rereplace applies backrefs", test.read("re.php"), "$a = fetchName();\n$b = fetchAge();\n");
		test.same("rereplace exits 0 on change", answer.exit, 0);

		test.write("ci.txt", "Hello HELLO hello\n");
		test.ft({"rereplace", "-i", "hello", "hi", "ci.txt"});
		test.same("rereplace -i is case-insensitive", test.read("ci.txt"), "hi hi hi\n");

		test.write("anchor.txt", "foo bar\nbar foo\nfoo baz\n");
		test.ft({"rereplace", "-m", "^foo", "FOO", "anchor.txt"});
		test.same("rereplace -m anchors at line starts", test.read("anchor.txt"), "FOO bar\nbar foo\nFOO baz\n");

		test.write("dotall.txt", "begin\nmiddle\nend\n");
		test.ft({"rereplace", "-s", "begin.*end", "gone", "dotall.txt"});
		test.same("rereplace -s spans newlines", test.read("dotall.txt"), "gone\n");

		test.write("tilde.txt", "path ~/thing here\n");
		test.ft({"rereplace", "~/thing", "~/other", "tilde.txt"});
		test.same("rereplace handles a pattern containing ~", test.read("tilde.txt"), "path ~/other here\n");

		test.write("first.txt", "num1 num2 num3\n");
		test.ft({"rereplace", "--first", "num\\d", "N", "first.txt"});
		test.same("rereplace --first replaces only the first match", test.read("first.txt"), "N num2 num3\n");

		test.write("window.txt", "alpha\nbeta\ngamma\nalpha\nbeta\n");
		test.ft({"rereplace", "--window", "2", "alpha\\nbeta", "one", "window.txt"});
		test.same("rereplace --window matches a line-spanning pattern", test.read("window.txt"), "one\ngamma\none\n");
	}

	void refusals(testCase& test) {
		test.write("badre.txt", "content\n");
		const programAnswer bad = test.ft({"rereplace", "(unclosed", "x", "badre.txt"});
		test.same("rereplace rejects a bad pattern with exit 1", bad.exit, 1);
		test.same("rereplace bad pattern leaves the file alone", test.read("badre.txt"), "content\n");
		test.check("rereplace bad pattern message mentions the pattern", bad.complains("pattern"), bad.errors);
		test.same("rereplace with no match exits 2", test.ft({"rereplace", "zzz\\d+", "x", "badre.txt"}).exit, 2);

		const programAnswer help = test.ft({"help", "rereplace"});
		test.check("help rereplace no longer documents --stdin", !help.says("--stdin"), help.output);
		test.check("help rereplace documents --expand", help.says("--expand"), help.output);
		test.write("rr.txt", "a\n");
		const programAnswer retired = test.ft({"rereplace", "--stdin", "rr.txt"}, {.input = "x\n"});
		test.check("rereplace --stdin is retired too", retired.exit == 1 && hasInAnyCase(retired.errors, "batch"),
			retired.all());
		test.check("the retirement does not misname the command", !hasInAnyCase(retired.errors, "replace --stdin"),
			retired.errors);
	}

	// A group the pattern lacks would silently make "costs $100" into "costs 0".
	void groupNumbers(testCase& test) {
		test.write("price.txt", "the price\n");
		const programAnswer overrun = test.ft({"rereplace", "the price", "costs $100", "price.txt"});
		test.same("group overrun is refused", overrun.exit, 1);
		test.check("group overrun names the group", overrun.complains("10"), overrun.errors);
		test.same("group overrun writes nothing", test.read("price.txt"), "the price\n");
		const programAnswer valid = test.ft({"rereplace", "the (price)", "a $1 of $total", "price.txt"});
		test.check("valid $1 with a literal $word still works", valid.exit == 0
			&& test.read("price.txt") == "a price of $total\n", valid.all());
		const programAnswer escaped = test.ft({"rereplace", "price", "worth \\$100", "price.txt"});
		test.check("escaped dollar passes and lands literally", escaped.exit == 0
			&& text::contains(test.read("price.txt"), "worth $100"), escaped.all());
	}

	void lineRange(testCase& test) {
		test.write("set.txt", "head\nold 1\nold 2\ntail\n");
		const programAnswer answer = test.ft({"setlines", "set.txt", "2", "3"}, {.input = "new only\n"});
		test.same("setlines swaps the range for the block", test.read("set.txt"), "head\nnew only\ntail\n");
		test.same("setlines exits 0 on change", answer.exit, 0);
		test.same("setlines beyond the end exits 1", test.ft({"setlines", "set.txt", "9", "9"}, {.input = "x\n"}).exit, 1);

		test.write("split.txt", "one\ntwo\nthree\n");
		const programAnswer indented = test.ft({"setlines", "split.txt", "2", "2"},
			{.input = "\t\t\t\t\tover-indented on purpose\n"});
		test.check("setlines writes the stdin block literally, indentation untouched",
			test.read("split.txt") == "one\n\t\t\t\t\tover-indented on purpose\nthree\n", indented.errors);
	}

	const testGroup GROUP("unit", {{"rereplace", patterns}, {"rereplace that refuses", refusals},
		{"rereplace with group numbers", groupNumbers}, {"setlines", lineRange}});
}
