// Adversarial gauntlet for ft batch. Each case states the expected result.
#include "testCase.h"

namespace {
	const std::string B = "@@ft-gauntlet-a1b2c3@@";

	std::string replacing(const std::string& anchor, const std::string& with) {
		return B + " replace\n" + anchor + "\n" + B + " with\n" + with + "\n";
	}

	std::string deleting(const std::string& anchor) {
		return B + " delete\n" + anchor + "\n";
	}

	// Whether ft batch ends with this exit code and leaves the file so.
	void checkBatch(testCase& test, const std::string& label, const std::string& file, const std::string& payload,
		int exit, const std::string& left) {
		const programAnswer answer = test.ft({"batch", file}, {.input = payload});
		test.check(label, answer.exit == exit && test.read(file) == left, answer.errors + test.read(file));
	}

	void manyEdits(testCase& test) {
		std::string lines;
		for(int number = 1; number <= 12; number++) lines += text::format("line %02d\n", number);
		test.write("many.txt", lines);
		std::string payload = replacing("line 09", "NINE");
		for(const int number : {3, 1, 12, 7, 4, 5, 11, 2, 8}) {
			payload += replacing(text::format("line %02d", number), text::format("L%02d", number));
		}
		const programAnswer answer = test.ft({"batch", "many.txt"}, {.input = payload});
		const std::string left = test.read("many.txt");
		test.check("10 out-of-order edits, adjacent lines", answer.exit == 0
			&& text::startsWith(left, "L01\nL02\nL03\nL04\nL05\n")
			&& text::contains(left, "L07\nL08\nNINE\nline 10\nL11\nL12\n"), answer.errors + left);

		test.write("edges.txt", "first\nmiddle\nlast\n");
		checkBatch(test, "delete first + last, replace the middle", "edges.txt",
			deleting("first") + deleting("last") + replacing("middle", "top\nmiddle"), 0, "top\nmiddle\n");
		test.write("noop.txt", "same\nchange\n");
		checkBatch(test, "no-op edit alongside a real one", "noop.txt",
			replacing("same", "same") + replacing("change", "CHANGED"), 0, "same\nCHANGED\n");
		test.write("adj.txt", "1\n2\n3\n4\n");
		checkBatch(test, "delete two adjacent lines", "adj.txt", deleting("2") + deleting("3"), 0, "1\n4\n");
	}

	void anchorsAndReplacements(testCase& test) {
		test.write("meta.txt", "target\n");
		checkBatch(test, "replacement containing boundary-like text", "meta.txt",
			replacing("target", "not-" + B + " really\n@@short@@ replace"), 0, "not-" + B + " really\n@@short@@ replace\n");
		test.write("blk.php", "<?php\nfunction a() {\n\t$x = 1;\n\t$y = 2;\n}\n");
		checkBatch(test, "multi-line tab anchor replaced", "blk.php", replacing("\t$x = 1;\n\t$y = 2;", "\t$z = 3;"), 0,
			"<?php\nfunction a() {\n\t$z = 3;\n}\n");
		test.write("empty.txt", "keep [drop] end\n");
		checkBatch(test, "empty with-section removes just the anchor", "empty.txt",
			B + " replace\n[drop]\n" + B + " with\n", 0, "keep  end\n");
		const std::string lengthy = text::repeat("x", 5000) + "\n";
		test.write("uni.txt", "héllo — wörld\n" + lengthy);
		checkBatch(test, "unicode anchor with a 5000-char line present", "uni.txt",
			replacing("héllo — wörld", "bonjour — monde"), 0, "bonjour — monde\n" + lengthy);
	}

	void lineEnds(testCase& test) {
		test.write("notrail.txt", "alpha\nomega");
		checkBatch(test, "final line edited, no trailing newline preserved", "notrail.txt", replacing("omega", "OMEGA"), 0,
			"alpha\nOMEGA");
		test.write("crlf.txt", "a\r\nb\r\nc\r\n");
		checkBatch(test, "CRLF file keeps CRLF through mixed ops", "crlf.txt", deleting("b") + replacing("c", "C"), 0,
			"a\r\nC\r\n");
	}

	void refusals(testCase& test) {
		test.write("ov.txt", "abcdef\n");
		checkBatch(test, "overlapping edits refused, file intact", "ov.txt",
			replacing("abcd", "X") + replacing("cdef", "Y"), 2, "abcdef\n");
		// Each matches once, but they collide.
		test.write("dup.txt", "one\ntwo\n");
		checkBatch(test, "same anchor used twice is refused", "dup.txt", replacing("one", "A") + replacing("one", "B"), 2,
			"one\ntwo\n");
		const std::string tabbed = "<?php\n\tif($a) {\n\t\trun();\n\t}\n";
		test.write("ws.php", tabbed);
		checkBatch(test, "whitespace-mismatched anchors in a batch are refused", "ws.php",
			replacing("    if($a) {", "    if($b) {") + deleting("        run();"), 2, tabbed);
	}

	const testGroup GROUP("gauntlet1", {{"many edits", manyEdits}, {"anchors and replacements", anchorsAndReplacements},
		{"line ends", lineEnds}, {"refusals", refusals}});
}
