// What ft batch says beyond done or refused: where an added declaration landed, where an anchor stops matching the
// file, and when a replacement writes text twice.
#include "batchPayload.h"
#include "testCase.h"

namespace {
	using batchPayload::END;
	using batchPayload::replacing;

	const std::string TOTAL = "\tpublic function calcTotal()";
	const std::string LEAVE_OUT = "if the edit leaves this line as it is, end the anchor and the replacement before it";

	void writeCart(testCase& test) {
		test.write("Cart.php", "<?php\nclass Cart\n{\n\tpublic function addItem()\n\t{\n\t\treturn 1;\n\t}\n\n"
			"\tpublic function removeItem()\n\t{\n\t\treturn 2;\n\t}\n\n" + TOTAL + "\n\t{\n\t\t$total = 0;\n"
			"\t\tif($total > 1) {\n\t\t\t$total = 1000;\n\t\t}\n\t\treturn $total;\n\t}\n}\n");
	}

	// quote = [\'"](?P<word>[a-z]+)é;
	void writePattern(testCase& test) {
		test.write("pattern.txt", "start\nquote = [\\'\"](?P<word>[a-z]+)é;\nend\n");
	}

	programAnswer tried(testCase& test, const std::string& file, const std::string& anchor,
		const std::string& with = "x") {
		return test.ft({"batch", "--dry", file}, {.input = replacing(anchor, with) + END});
	}

	void addedMethods(testCase& test) {
		writeCart(test);
		const std::string subtotal = "\tpublic function subtotal()\n\t{\n\t\treturn 0;\n\t}\n\n";
		const programAnswer between = test.ft({"batch", "--json", "--dry", "Cart.php"},
			{.input = replacing(TOTAL, subtotal + TOTAL) + END});
		test.check("batch --json names where an added method landed, between its neighbours, among what to check",
			between.exit == 0
			&& between.says(R"("check":["added subtotal() at L14, between removeItem() and calcTotal())"), between.all());
		const programAnswer last = tried(test, "Cart.php", "\t}\n}",
			"\t}\n\n\tpublic function isEmpty()\n\t{\n\t\treturn true;\n\t}\n}");
		test.check("batch names an added method that ends its class",
			last.exit == 0 && last.says("added isEmpty() at L23, after calcTotal(), last in class Cart"), last.all());
		const std::string renamed = "\tpublic function calculateTotal()";
		const programAnswer rename = tried(test, "Cart.php", TOTAL, renamed);
		test.check("a renamed method is not reported as added", rename.exit == 0 && !rename.says("added "), rename.output);
		const programAnswer both = tried(test, "Cart.php", TOTAL, subtotal + renamed);
		test.check("a rename and an addition in one edit name the added one alone, beside the renamed", both.exit == 0
			&& both.says("Cart.php: added subtotal() at L14, between removeItem() and calculateTotal() — ")
			&& both.says("— if the task says where each goes, check it is there, and move any that is not"), both.all());
	}

	void anchorsOfSeveralLines(testCase& test) {
		writeCart(test);
		const programAnswer miss = tried(test, "Cart.php",
			"\tpublic function removeItem()\n\t{\n\t\treturn 2;\n\t}\n\n\tpublic function isEmpty()");
		test.check("a multi-line anchor miss names the lines that match and the first that differs", miss.exit == 2
			&& miss.complains("anchor lines 1-5 match L9-13; anchor line 6 'public function isEmpty()' is L14"
				" 'public function calcTotal()' in the file"), miss.errors);
		const programAnswer joined = tried(test, "Cart.php",
			"\tpublic function addItem()\n\t{\n\t\treturn 1;\n\t}\n\n" + TOTAL);
		test.check("an anchor that joins two places apart in the file says where its rest is and to send two ops",
			joined.exit == 2 && joined.complains("anchor lines 1-5 match L4-8; anchor line 6 'public function calcTotal()' is at"
				" L14, not L9: L9-13 lie between, from 'public function removeItem()'. The anchor joins two places that are apart"
				" in the file: send each place as its own op, and leave L9-13 as they are"), joined.errors);
		const programAnswer indented = tried(test, "Cart.php", "\t\tif($total > 1) {\n\t\t\t\t$total = 1000;");
		test.check("a whitespace-only miss counts the indent on both sides", indented.exit == 2
			&& indented.complains("anchor line 1 matches L17; anchor line 2 differs from L18 only in whitespace — file L18:"
				R"( 3 tabs + "$total = 1000;"; anchor: 4 tabs + "$total = 1000;")"), indented.errors);
	}

	void linesCopiedWrongly(testCase& test) {
		writeCart(test);
		const programAnswer unlike = tried(test, "Cart.php", "\t\treturn 1;\n\t}\n}");
		test.check("two lines that are not one line copied wrongly get no first difference",
			unlike.exit == 2 && !unlike.complains("first difference"), unlike.errors);
		const std::string start = "\tpublic function addItem()\n\t{\n\t\treturn 11;";
		const programAnswer last = tried(test, "Cart.php", start);
		test.check("a last line copied wrongly may be left out of the anchor", last.exit == 2 && last.complains(LEAVE_OUT),
			last.errors);
		const programAnswer middle = tried(test, "Cart.php", start + "\n\t}");
		test.check("one in the middle may not", middle.exit == 2 && middle.complains("first difference")
			&& !middle.complains(LEAVE_OUT), middle.errors);
		test.check("a rest of only braces is not taken for a second place",
			middle.exit == 2 && !middle.complains("apart in the file"), middle.errors);
	}

	void backslashes(testCase& test) {
		writePattern(test);
		const programAnswer added = tried(test, "pattern.txt", "start\nquote = [\\'\\\"](?P<word>[a-z]+)é;\nend");
		test.check("an anchor line that differs by one backslash shows both lines from there on", added.exit == 2
			&& added.complains(R"(in the file; first difference at character 12: '\"](?P<word>[a-)")
			&& added.complains(R"(in the anchor, '"](?P<word>[a-)"), added.errors);
		test.check("and says how JSON writes the quote alone", added.complains("the anchor has a backslash there that the"
			R"( file has not: in a JSON argument a quote alone is \" and each backslash of the text is \\)"), added.errors);
		const programAnswer bare = tried(test, "pattern.txt", "start\nquote = ['\"](?P<word>[a-z]+)é;\nend");
		test.check("a backslash left out of the anchor is named as well",
			bare.complains("the file has a backslash there that the anchor has not"), bare.errors);
		const programAnswer other = tried(test, "pattern.txt", "start\nquote = [\\'\"](?P<text>[a-z]+)é;\nend");
		test.check("a line that parts in a word says nothing of backslashes",
			other.complains("first difference") && !other.complains("backslash"), other.errors);
		test.write("path.txt", R"($path = "C:\\Data\\demo\\Tool";)" "\n");
		const programAnswer path = tried(test, "path.txt", R"(C:\Data\demo\Tool)");
		test.check("and its missing backslash is named", path.complains("first difference at character 4: ")
			&& path.complains("the file has 2 backslashes there, 4 in the JSON; the anchor has 1"), path.errors);
	}

	void spaces(testCase& test) {
		writePattern(test);
		const std::string oneTooMany = "the anchor has 1 space there that the file has not";
		const programAnswer line = tried(test, "pattern.txt", "start\nquote = [\\'\"] (?P<word>[a-z]+)é;\nend");
		test.check("a space too many in the anchor is named in words", line.complains("; " + oneTooMany + ": take that out"),
			line.errors);
		const programAnswer part = tried(test, "pattern.txt", "[\\'\"](?P<word> [a-z]+)");
		test.check("an anchor that is a part of a line is laid beside that part", part.complains(
			"first difference at character 15: ' [a-z]+)' in the anchor, '[a-z]+)") && part.complains(oneTooMany), part.errors);
		const programAnswer inner = tried(test, "pattern.txt", "quote =  [\\'\"](?P<word>[a-z]+)é;");
		test.check("so is one inside a line that is the same but for its blanks",
			inner.complains(oneTooMany + ": take that out. Copy the anchor verbatim"), inner.errors);
	}

	void doubledText(testCase& test) {
		test.write("patterns.php", "<?php\n$slug = '/^[a-z]{1,3}$/';\n$flags = 7;\n");
		const std::string replacement = "$slug = '/^[a-z]{1,5}$/';";
		const programAnswer twice = tried(test, "patterns.php", "$slug = '/^[a-z]{1,3}$/'", replacement);
		test.check("a replacement that repeats the text after its anchor is named, with the line as it now reads",
			twice.exit == 0 && twice.says("note: patterns.php L2 edit #1: the replacement ends with ';' and the file already had"
				" ';' right after the anchor, so the line now reads: " + replacement
				+ "; — if ';' was meant once, end the anchor after it too"), twice.all());
		const programAnswer once = tried(test, "patterns.php", "$slug = '/^[a-z]{1,3}$/';", replacement);
		test.check("an anchor that takes in the line end gets no doubled-text note",
			once.exit == 0 && !once.says("right after the anchor"), once.all());
	}

	const testGroup GROUP("unit", {{"batch names added methods", addedMethods},
		{"batch anchors of several lines", anchorsOfSeveralLines}, {"batch anchors copied wrongly", linesCopiedWrongly},
		{"batch anchors and backslashes", backslashes}, {"batch anchors and spaces", spaces},
		{"batch text written twice", doubledText}});
}
