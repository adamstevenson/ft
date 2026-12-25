// ft show by lines and bytes, and the reads that find their span by content: def, show --around and --from, and
// grep --block.
#include "answerWords.h"
#include "regex.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	void header(testCase& test) {
		test.write("show.php", "<?php\nfunction a() {\n\treturn 1;   \n}\n");
		const programAnswer whole = test.ft({"show", "show.php"});
		test.check("show heads a read with one line: the range, the end of the file and the indent",
			whole.says("show.php: lines 1-4 of 4 (end of file), tabs\n1:<?php\n"), whole.all());
		test.check("show names no line endings when they are plain LF", !whole.says("LF"), whole.output);
		const programAnswer facts = test.ft({"show", "--facts", "show.php"});
		test.check("show --facts prints the full header with the line endings", facts.says("line endings LF"), facts.all());
		test.check("show prints content verbatim so anchors copy cleanly", facts.says("\treturn 1;   "), facts.output);
		test.same("show exits 0", facts.exit, 0);
		const programAnswer range = test.ft({"show", "show.php", "2", "3"});
		test.check("show accepts a line range", range.says("function a()") && !range.says("<?php"), range.all());

		test.write("nd1.txt", "x\n");
		const programAnswer noDiff = test.ft({"show", "--no-diff", "nd1.txt"});
		test.check("every command accepts --no-diff as a no-op", noDiff.exit == 0, noDiff.all());
		const programAnswer content = test.ft({"show", "INSERT INTO figures"});
		test.check("a whitespace-bearing missing file is flagged as content-looking", content.exit == 1
			&& content.complains("content, not a file name"), content.all());
	}

	void lines(testCase& test) {
		test.write("ten.txt", "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n");
		const programAnswer last = test.ft({"show", "--last", "3", "ten.txt"});
		test.check("show --last N prints the final N lines, like tail -n N",
			last.says("8:8\n9:9\n10:10") && !last.says("7:7"), last.all());
		test.check("show says a read that reached the last line reached the end of the file",
			last.says("lines 8-10 of 10 (end of file)"), last.output);
		const programAnswer middle = test.ft({"show", "ten.txt", "2", "4"});
		test.check("show says nothing of the end of the file when the read stops before it", middle.says("lines 2-4 of 10")
			&& !middle.says("end of file"), middle.all());
		const programAnswer facts = test.ft({"show", "--facts", "--last", "3", "ten.txt"});
		test.check("show --facts names the file size in its header", facts.says("21 bytes"), facts.all());
		test.write("wide.txt", "short\n" + text::repeat("x", 50) + "\n");
		const programAnswer clipped = test.ft({"show", "--clip", "10", "wide.txt"});
		test.check("show --clip cuts a long line and counts what it cut, like cut -c1-N",
			hasAll(clipped.output, {"1:short\n", "2:xxxxxxxxxx… [+40B]"}), clipped.all());
	}

	void bytes(testCase& test) {
		test.write("oneline.json", "{\"alpha\":1,\"beta\":2,\"gamma\":3}");
		const programAnswer first = test.ft({"show", "--bytes", "9", "oneline.json"});
		test.check("show --bytes N prints the first N bytes, like head -c N",
			first.says("{\"alpha\":") && !first.says("beta"), first.all());
		const programAnswer last = test.ft({"show", "--bytes", "-3", "oneline.json"});
		test.check("show --bytes -N prints the last N bytes, like tail -c N", last.says(":3}") && !last.says("alpha"),
			last.all());
		const programAnswer fromZero = test.ft({"show", "--bytes", "0-9", "oneline.json"});
		test.check("show --bytes 0-N prints the first N bytes", fromZero.exit == 0 && fromZero.output == first.output,
			fromZero.all());
		const programAnswer range = test.ft({"show", "--bytes", "2-8", "oneline.json"});
		test.check("show --bytes A-B prints that byte range, counted from 1", range.says("\"alpha\"")
			&& hasNone(range.output, {"{", ":1"}), range.all());
	}

	void whitespaceMap(testCase& test) {
		test.write("wsmap.php", "class X {\n\tfunction a() {\n\t\treturn 1;\n\t}\n    spaces_anomaly()\n        deeper\n"
			"\tfunction b() {\n\t\treturn 2;\n\t}\n}\n");
		const programAnswer mixed = test.ft({"show", "wsmap.php"});
		test.check("show maps indentation regions and the spaces anomaly stands out",
			mixed.says("indent: L2-4 tabs · L5-6 spaces · L7-10 tabs"), mixed.all());
		test.write("wsmap.txt", "one\r\ntwo\r\n\tthree\r\n");
		const programAnswer crlf = test.ft({"show", "wsmap.txt"});
		test.check("show reports CRLF endings and the tab region", crlf.says("(end of file), CRLF line endings, tabs"),
			crlf.all());
	}

	// Two methods side by side: a read of one has to stop at its own closing brace.
	void writeCart(testCase& test) {
		test.write("car.php", "<?php\nclass Cart {\n\tfunction total() {\n\t\t$t = 0;\n\t\treturn $t;\n\t}\n"
			"\tfunction name() {\n\t\treturn 'x';\n\t}\n}\n");
	}

	void checkBlock(testCase& test, const std::string& label, const programAnswer& answer, const Strings& has,
		const Strings& lacks) {
		test.check(label, answer.exit == 0 && hasAll(answer.output, has) && hasNone(answer.output, lacks), answer.all());
	}

	void methods(testCase& test) {
		writeCart(test);
		checkBlock(test, "def returns the named method body, brace-balanced", test.ft({"def", "total", "car.php"}),
			{"function total()", "return $t;"}, {"function name()"});
		checkBlock(test, "def lands on the declaration, not the earlier body", test.ft({"def", "name", "car.php"}),
			{"return 'x';"}, {"return $t;"});
		checkBlock(test, "show --around reads the enclosing block of a match",
			test.ft({"show", "--around", "/function name/", "car.php"}), {"return 'x';"}, {"return $t;"});
		checkBlock(test, "show --from/--to reads the inclusive span between two anchors",
			test.ft({"show", "--from", "/function total/", "--to", "/return \\$t;/", "car.php"}),
			{"function total()", "return $t;"}, {"function name()"});
	}

	void otherBlocks(testCase& test) {
		test.write("ind.py", "def outer():\n    x = 1\n    return x\n\ndef other():\n    return 2\n");
		checkBlock(test, "def bounds a python block by indentation", test.ft({"def", "outer", "ind.py"}), {"return x"},
			{"def other"});
		test.write("strb.php", "<?php\nfunction q() {\n\t$s = '}';  // trailing }\n\treturn $s;\n}\n"
			"function after() {\n\treturn 9;\n}\n");
		checkBlock(test, "def ignores braces inside strings and comments", test.ft({"def", "q", "strb.php"}),
			{"return $s;"}, {"function after()"});
		test.write("blk.php", "<?php\nfunction one() {\n\t$k = 1;\n\treturn $k;\n}\n"
			"function two() {\n\t$k = 2;\n\treturn $k;\n}\n");
		checkBlock(test, "grep --block expands a match to its enclosing block",
			test.ft({"grep", "--block", "\\$k = 1", "blk.php"}), {"function one()", "return $k;"}, {"function two()"});
	}

	void notesOnBlocks(testCase& test) {
		test.write("amb.php", "<?php\nclass A {\n\tfunction handle() {\n\t\treturn 1;\n\t}\n}\n"
			"class B {\n\tfunction handle() {\n\t\treturn 2;\n\t}\n}\n");
		const programAnswer several = test.ft({"def", "handle", "amb.php"});
		test.check("def shows the first of several declarations and notes the rest",
			several.exit == 0 && several.says("return 1;") && regex::matches("~^note: .*L8~m", several.output), several.all());
		test.write("broke.php", "<?php\nfunction broken() {\n\tif (x) {\n\t\treturn 1;\n");
		const programAnswer open = test.ft({"def", "broken", "broke.php"});
		test.check("def on an unclosed block reads to EOF and says so", open.exit == 0 && open.says("return 1;")
			&& regex::matches("~^note: .*not closed~mi", open.output), open.all());
	}

	void scripts(testCase& test) {
		test.write("scriptphp", "#!/usr/bin/env php\n<?php\nfunction foo() {\n\treturn 1;\n}\n"
			"function bar() {\n\treturn 2;\n}\n");
		const programAnswer php = test.ft({"def", "foo", "scriptphp"});
		test.check("def resolves a brace block in an extensionless php script by shebang",
			php.exit == 0 && php.says("return 1;") && !php.says("function bar()") && !hasInAnyCase(php.errors, "paragraph"),
			php.all());
		test.write("scriptpy", "#!/usr/bin/env python3\ndef outer():\n    return 7\n\ndef other():\n    return 8\n");
		checkBlock(test, "def resolves an indented block in an extensionless python script by shebang",
			test.ft({"def", "outer", "scriptpy"}), {"return 7"}, {"def other"});
	}

	const testGroup GROUP("unit", {{"show", header}, {"show of lines", lines}, {"show of bytes", bytes},
		{"show maps whitespace", whitespaceMap}, {"reads of a method", methods}, {"reads of other blocks", otherBlocks},
		{"notes on a block read", notesOnBlocks}, {"reads of scripts without an extension", scripts}});
}
