// The second, nastier round of cases for ft batch.
#include "files.h"
#include "regex.h"
#include "testCase.h"

namespace {
	const std::string B = "@@ft-round2-9z8y7x@@";

	std::string replacing(const std::string& anchor, const std::string& with) {
		return B + " replace\n" + anchor + "\n" + B + " with\n" + with + "\n";
	}

	// Whether ft batch ends with this exit code and leaves the file so.
	void checkBatch(testCase& test, const std::string& label, const std::string& file, const std::string& payload,
		int exit, const std::string& left) {
		const programAnswer answer = test.ft({"batch", file}, {.input = payload});
		test.check(label, answer.exit == exit && test.read(file) == left, answer.errors + test.read(file));
	}

	void wholeFiles(testCase& test) {
		test.write("whole.txt", "a\nb\nc\n");
		checkBatch(test, "anchor spanning the whole file", "whole.txt", replacing("a\nb\nc", "Z"), 0, "Z\n");
		test.write("all.txt", "p\nq\n");
		const programAnswer emptied = test.ft({"batch", "all.txt"}, {.input = B + " delete\np\n" + B + " delete\nq\n"});
		test.check("deleting every line leaves an empty file",
			emptied.exit == 0 && files::isFile(test.pathOf("all.txt")) && test.read("all.txt").empty(),
			emptied.errors + test.read("all.txt"));
		test.write("first.txt", "one\ntwo\n");
		checkBatch(test, "prepend to the first line via replace", "first.txt", replacing("one", "zero\none"), 0,
			"zero\none\ntwo\n");

		std::string lines;
		std::string payload;
		std::string left;
		for(int number = 1; number <= 100; number++) {
			lines += text::format("row %03d\n", number);
			left += text::format("R%03d\n", number);
			payload.insert(0, replacing(text::format("row %03d", number), text::format("R%03d", number)));
		}
		test.write("big.txt", lines);
		checkBatch(test, "100 edits in one batch", "big.txt", payload, 0, left);
	}

	void textThatMisleads(testCase& test) {
		test.write("smug.txt", "start\n" + B + " with\nend\n");
		checkBatch(test, "file content containing a boundary line is not confused", "smug.txt",
			replacing("start", "START"), 0, "START\n" + B + " with\nend\n");
		test.write("blank.txt", "top\n\nmid\n\nbot\n");
		checkBatch(test, "blank lines inside anchor and replacement", "blank.txt", replacing("\nmid\n", "\nMID\n"), 0,
			"top\n\nMID\n\nbot\n");
		test.write("re.txt", "value = a.*b[0-9]+\n");
		checkBatch(test, "regex metacharacters are literal in anchors", "re.txt", replacing("a.*b[0-9]+", "MATCHED"), 0,
			"value = MATCHED\n");
	}

	void bytesAndLinks(testCase& test) {
		const std::string latin = "<?php\n// \xA9 V\xE9ritable\nclass a { function old() {} }\n";
		test.write("x.class", latin);
		checkBatch(test, "high-byte .class content survives byte-exact", "x.class",
			replacing("class a { function old() {} }", "class a { function new1() {} }"), 0,
			text::replace("old()", "new1()", latin));
		test.write("c2.txt", "x\r\ny\r\n");
		checkBatch(test, "introduced line adopts CRLF", "c2.txt", replacing("x", "x\nmid"), 0, "x\r\nmid\r\ny\r\n");

		test.write("real.txt", "sym\n");
		test.makeLink(test.pathOf("real.txt"), "link.txt");
		const programAnswer linked = test.ft({"batch", "link.txt"}, {.input = replacing("sym", "SYM")});
		test.check("editing through a symlink keeps the link", linked.exit == 0 && files::isLink(test.pathOf("link.txt"))
			&& test.read("real.txt") == "SYM\n", linked.errors + test.read("real.txt"));
		test.write("ro.txt", "locked\n", 0444);
		const programAnswer locked = test.ft({"batch", "ro.txt"}, {.input = replacing("locked", "unlocked")});
		test.check("read-only file is not corrupted", test.read("ro.txt") == "locked\n",
			locked.errors + " exit=" + std::to_string(locked.exit));
	}

	void refusals(testCase& test) {
		test.write("orph.txt", "z\n");
		checkBatch(test, "a leading with-section is rejected", "orph.txt", B + " with\nz\n", 1, "z\n");
		test.write("amb.txt", "dup\nother\ndup\n");
		const programAnswer ambiguous = test.ft({"batch", "amb.txt"}, {.input = replacing("dup", "X")});
		test.check("ambiguous anchor refused with sites listed", ambiguous.exit == 2
			&& regex::matches("~line \\d+~", ambiguous.errors) && test.read("amb.txt") == "dup\nother\ndup\n", ambiguous.errors);
		test.write("stray.txt", "s\n");
		const programAnswer stray = test.ft({"batch", "stray.txt"}, {.input = replacing("s", "S") + B + "\nleftover junk\n"});
		test.check("text after the terminator does not silently vanish", stray.exit != 0 || test.read("stray.txt") == "S\n",
			stray.errors + test.read("stray.txt"));
	}

	const testGroup GROUP("gauntlet2", {{"whole files", wholeFiles}, {"text that misleads", textThatMisleads},
		{"bytes and links", bytesAndLinks}, {"refusals", refusals}});
}
