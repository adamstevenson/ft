// ft batch puts new text in as it is written, never indented anew, and takes whole lines out when it deletes.
#include "batchPayload.h"
#include "testCase.h"

namespace {
	using namespace batchPayload;

	void continuations(testCase& test) {
		checkEdit(test, "replace-to-append lands the continuation at the anchor indent", {.file = "append.txt",
			.before = "class C\n\t\titems = 1\nend\n", .payload = replacing("items = 1", "items = 1\n\t\tlog()"),
			.after = "class C\n\t\titems = 1\n\t\tlog()\nend\n"});
		checkEdit(test, "single-line replace splices an indented with verbatim", {.file = "single.txt",
			.before = "class C\n\t\t\tthrow old;\nend\n", .payload = replacing("throw old;", "\t\t\tthrow new;"),
			.after = "class C\n\t\t\t\t\t\tthrow new;\nend\n"});
		checkEdit(test, "splice covers multi-line replace payloads verbatim", {.file = "insert.php",
			.before = "<?php\nfunction f() {\n    alpha();\n}\n",
			.payload = replacing("alpha();", "alpha();\nlogOne();\nlogTwo();") + END,
			.after = "<?php\nfunction f() {\n    alpha();\nlogOne();\nlogTwo();\n}\n"});
		checkEdit(test, "splice keeps blank lines empty (no trailing whitespace)", {.file = "blank.php",
			.before = "<?php\nfunction f() {\n    alpha();\n}\n", .payload = replacing("alpha();", "one();\n\ntwo();") + END,
			.after = "<?php\nfunction f() {\n    one();\n\ntwo();\n}\n"});
	}

	// An anchor without its line's indent matches after it, and the lines below the first land at the column they carry.
	void flushLeftAnchors(testCase& test) {
		const programAnswer flush = checkEdit(test, "splice: flush-left multi-line with lands verbatim", {.file = "sp.php",
			.before = "<?php\nfunction f() {\n    alpha();\n    beta();\n}\n",
			.payload = replacing("alpha();", "// note\nif($x) {\n    gamma();\n}") + END,
			.after = "<?php\nfunction f() {\n    // note\nif($x) {\n    gamma();\n}\n    beta();\n}\n"});
		test.check("splice does not announce a re-indent", !flush.says("re-indented"), flush.output);
		checkEdit(test, "splice keeps the with lines verbatim over a tab file", {.file = "tab.php",
			.before = "<?php\nfunction f() {\n\talpha();\n\tbeta();\n}\n",
			.payload = replacing("alpha();", "if ($x) {\n    gamma();\n}") + END,
			.after = "<?php\nfunction f() {\n\tif ($x) {\n    gamma();\n}\n\tbeta();\n}\n"});
		checkEdit(test, "splice places a flush-first continuation verbatim", {.file = "align.txt",
			.before = "x\n    foo();\ny\n", .payload = replacing("foo();", "bar(a,\n     b);") + END,
			.after = "x\n    bar(a,\n     b);\ny\n"});
		checkEdit(test, "splice keeps the with lines verbatim onto a tab anchor", {.file = "taba.txt",
			.before = "k\n\tcall();\nm\n", .payload = replacing("call();", "if (a) {\n\tgo(x,\n\t   y);\n}") + END,
			.after = "k\n\tif (a) {\n\tgo(x,\n\t   y);\n}\nm\n"});
		checkEdit(test, "splice does not convert indent widths", {.file = "width.txt", .before = "r\n    hub();\ns\n",
			.payload = replacing("hub();", "if (q) {\n  core();\n}") + END, .after = "r\n    if (q) {\n  core();\n}\ns\n"});
	}

	void indentedText(testCase& test) {
		checkEdit(test, "splice re-indent leaves a true mid-line splice verbatim", {.file = "mid.txt",
			.before = "    foo(); bar();\n", .payload = replacing("bar();", "x();\ny();") + END,
			.after = "    foo(); x();\ny();\n"});
		checkEdit(test, "splice re-indent leaves baked-indent anchors verbatim", {.file = "baked.php",
			.before = "<?php\nfunction f() {\n    alpha();\n    beta();\n}\n",
			.payload = replacing("    alpha();\n    beta();", "    one();\n    two();") + END,
			.after = "<?php\nfunction f() {\n    one();\n    two();\n}\n"});
		checkEdit(test, "splice: an indented with stacks on the anchor lead", {.file = "dedent.txt",
			.before = "a\n\t\tcall();\nb\n", .payload = replacing("call();", "\t\tfirst();\n\tclose\n\tafter") + END,
			.after = "a\n\t\t\t\tfirst();\n\tclose\n\tafter\nb\n"});
		checkEdit(test, "splice: a one-tab anchor substring keeps the outer tab", {.file = "outer.txt",
			.before = "a\n\t\tcall();\nb\n", .payload = replacing("\tcall();", "\t\tfirst();\n\tclose\n\tafter") + END,
			.after = "a\n\t\t\tfirst();\n\tclose\n\tafter\nb\n"});
	}

	void deletedLines(testCase& test) {
		checkEdit(test, "delete removes the whole line", {.file = "m2.txt", .before = "keep\ndrop\nkeep2\n",
			.payload = deleting("drop"), .after = "keep\nkeep2\n"});
		checkEdit(test, "batch delete of an indented line leaves no orphaned whitespace", {.file = "del1.php",
			.before = "<?php\n$a = 1;\n\t$b = 2;\n$c = 3;\n", .payload = deleting("$b = 2;") + END,
			.after = "<?php\n$a = 1;\n$c = 3;\n"});
		checkEdit(test, "batch delete of a mid-line substring keeps the line and its indent", {.file = "del2.txt",
			.before = "\tfoo(); bar();\n", .payload = deleting(" bar();") + END, .after = "\tfoo();\n"});
	}

	// A block taken out from between two blank lines leaves one of them.
	void blankLines(testCase& test) {
		checkEdit(test, "block delete absorbs the doubled blank it exposes", {.file = "gap.txt",
			.before = "top()\n\nmiddle()\nbody()\n\nbottom()\n", .payload = deleting("middle()\nbody()") + END,
			.after = "top()\n\nbottom()\n"});
		checkEdit(test, "a single blank neighbour is left alone", {.file = "gap3.txt", .before = "top()\nmid()\n\nbottom()\n",
			.payload = deleting("mid()") + END, .after = "top()\n\nbottom()\n"});
		checkEdit(test, "contiguous line deletes absorb the doubled blank once", {.file = "gap4.txt",
			.before = "top()\n\nmid()\nbody()\n\nbottom()\n", .payload = deleting("mid()") + deleting("body()") + END,
			.after = "top()\n\nbottom()\n"});
		checkEdit(test, "replace-with-empty absorbs the blank like delete", {.file = "gap5.txt", .before = "a\n\nX\n\nb\n",
			.payload = section("replace", "X") + section("with") + END, .after = "a\n\nb\n"});
	}

	const testGroup GROUP("unit", {{"batch keeps the lines of a with", continuations},
		{"batch with an anchor less its indent", flushLeftAnchors}, {"batch with indented text", indentedText},
		{"batch deletes whole lines", deletedLines}, {"batch deletes and blank lines", blankLines}});
}
