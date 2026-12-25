// ft batch on one file: its edits by their anchors, all of them or none, and what it says of an anchor that fails.
#include "answerWords.h"
#include "batchPayload.h"
#include "files.h"
#include "regex.h"
#include "testCase.h"

namespace {
	using namespace answerWords;
	using namespace batchPayload;

	void swaps(testCase& test) {
		test.write("multi.php", "start\nold line 1\nold line 2\nend\n");
		const programAnswer block = test.ft({"batch", "multi.php"},
			{.input = replacing("old line 1\nold line 2", "new single line")});
		test.same("replace --stdin swaps a multi-line block", test.read("multi.php"), "start\nnew single line\nend\n");
		test.same("replace --stdin exits 0 on change", block.exit, 0);

		test.write("greek.txt", "alpha\nbeta\ngamma\ndelta\n");
		const programAnswer two = test.ft({"batch", "greek.txt"},
			{.input = replacing("alpha", "ALPHA") + replacing("gamma", "GAMMA")});
		test.check("batch applies every edit", test.read("greek.txt") == "ALPHA\nbeta\nGAMMA\ndelta\n", two.all());
		test.same("batch exits 0", two.exit, 0);
		test.check("batch reports the edit count", two.says("2 edit"), two.output);
		checkEdit(test, "batch applies independent edits in one pass", {.file = "order.txt", .before = "one two three\n",
			.payload = replacing("one two", "ONE TWO") + replacing("three", "THREE"), .after = "ONE TWO THREE\n"});
		checkEdit(test, "a plain boundary still means replace", {.file = "m5.txt", .before = "old\n",
			.payload = replacing("old", "new"), .after = "new\n"});
		checkEdit(test, "batch replace may target part of a line", {.file = "partial.txt",
			.before = "- [entry](a.md) - tail text\nsecond\n", .payload = replacing("(a.md)", "(b.md)") + END,
			.after = "- [entry](b.md) - tail text\nsecond\n"});
		checkEdit(test, "C: trailing whitespace in the file is tolerated", {.file = "c2.php", .before = "<?php\n$a = 1;   \n",
			.payload = replacing("$a = 1;", "$a = 9;"), .after = "<?php\n$a = 9;   \n"});
	}

	// One bad anchor leaves the file as it was.
	void allOrNothing(testCase& test) {
		const programAnswer failed = checkRefusal(test, "a single failed anchor writes nothing", {.file = "atomic.txt",
			.content = "keep\nchange me\n",
			.payload = replacing("change me", "CHANGED") + replacing("not present anywhere", "x")});
		test.same("a failed batch exits 2", failed.exit, 2);
		test.check("the failing anchor is named", failed.complains("not present anywhere"), failed.errors);
		const programAnswer mixed = checkRefusal(test, "a bad anchor aborts the whole mixed batch", {.file = "m4.txt",
			.content = "a\nb\n", .payload = deleting("a") + deleting("not here")});
		test.same("the aborted mixed batch exits 2", mixed.exit, 2);
	}

	// Each edit sees what the one before it left.
	void inOrder(testCase& test) {
		checkEdit(test, "same-line edits apply sequentially", {.file = "seq.txt", .before = "abcdef\n",
			.payload = replacing("abcdef", "abcXef") + replacing("abcXef", "DONE"), .after = "DONE\n"});
		checkRefusal(test, "an edit whose anchor a prior edit consumed is a miss",
			{.file = "seqmiss.txt", .content = "abcdef\n", .payload = replacing("abcd", "X") + replacing("cdef", "Y"),
			.words = "not found"});
		test.same("that batch writes nothing", test.read("seqmiss.txt"), "abcdef\n");
		const programAnswer mixed = checkEdit(test, "mixed ops apply in one call", {.file = "m1.txt",
			.before = "alpha\nbeta\ngamma\ndelta\n",
			.payload = deleting("beta") + replacing("gamma", "GAMMA-NOTE") + replacing("alpha", "ALPHA"),
			.after = "ALPHA\nGAMMA-NOTE\ndelta\n"});
		test.check("mixed ops exit 0", mixed.exit == 0, mixed.errors);
	}

	// Which of several places is meant is for the caller to say.
	void ambiguousAnchors(testCase& test) {
		const programAnswer twice = checkRefusal(test, "ambiguity writes nothing", {.file = "dup.txt",
			.content = "dup\ndup\n", .payload = replacing("dup", "X")});
		test.same("an ambiguous anchor fails the batch", twice.exit, 2);
		test.check("ambiguity reports how many sites matched", twice.complains("2"), twice.errors);

		const programAnswer loose = checkRefusal(test, "C: an ambiguous loose match writes nothing", {.file = "c3.php",
			.content = "<?php\n\tcall();\n        call();\n", .payload = replacing("call();", "moved();")});
		test.same("C: an ambiguous loose match still fails", loose.exit, 2);

		const std::string rows = "row 1\nrow 10\nrow 100\n";
		const programAnswer exact = checkRefusal(test, "an ambiguous exact anchor is never rescued by loose matching",
			{.file = "amb.txt", .content = rows, .payload = replacing("row 1", "CHANGED")});
		test.same("the ambiguous anchor leaves the file untouched", test.read("amb.txt"), rows);
		test.check("the ambiguity report lists the sites", regex::matches("~line \\d+~", exact.errors), exact.errors);

		// "aa" lies in "aaa" twice, the two overlapping.
		const programAnswer overlapping = checkRefusal(test, "overlapping anchor writes nothing", {.file = "overlap.txt",
			.content = "aaa\n", .payload = replacing("aa", "XX") + END});
		test.check("overlapping anchor is ambiguous, not unique", overlapping.exit != 0, overlapping.all());

		checkRefusal(test, "ambiguous-anchor message suggests the @line hint", {.file = "same.txt", .content = "same\nsame\n",
			.payload = replacing("same", "other") + END, .words = "@<line>"});
	}

	// Matching is exact: spaces for the tabs of the file, or the other way round, are a miss.
	void whitespaceMisses(testCase& test) {
		const std::string tabbed = "<?php\n\tif($x) {\n\t\treturn 1;\n\t}\n";
		const programAnswer spaces = checkRefusal(test, "a whitespace-only difference now refuses", {.file = "ws.php",
			.content = tabbed, .payload = replacing("    if($x) {", "    if($y) {")});
		test.same("the refused whitespace anchor leaves the file untouched", test.read("ws.php"), tabbed);
		const std::string body = "<?php\nfunction go() {\n\tif($x) {\n\t\treturn 1;\n\t}\n}\n";
		checkRefusal(test, "C: a space anchor is refused against a tab-indented file", {.file = "c1.php", .content = body,
			.payload = replacing("    if($x) {\n        return 1;", "    if($y) {\n        return 2;")});
		test.same("C: the refused file keeps its tabs", test.read("c1.php"), body);
		checkRefusal(test, "a whitespace-only miss is refused, not loose-matched", {.file = "loose.php",
			.content = "<?php\n\tif($a) {\n\t}\n", .payload = replacing("    if($a) {", "    if($b) {")});
		checkRefusal(test, "a tab anchor against a space file is refused, not loose-matched", {.file = "spaces.txt",
			.content = "a\n  if (x) {\n    inner();\n  }\nb\n",
			.payload = replacing("\tinner();", "first();\nif (y) {\n  deep();\n}") + END});
		checkRefusal(test, "a whitespace-differing delete anchor is refused, not loose-matched", {.file = "dblank.php",
			.content = "<?php\nfunction a()\n{\n\treturn 1;\n}\n\nfunction old()\n{\n\treturn 0;\n}\n\n"
				"function b()\n{\n\treturn 2;\n}\n",
			.payload = deleting("function old()\n{\n  return 0;\n}\n") + END});
	}

	void hintsOnMisses(testCase& test) {
		test.write("ws.php", "<?php\n\tif($x) {\n\t\treturn 1;\n\t}\n");
		const programAnswer near = test.ft({"batch", "ws.php"}, {.input = replacing("\tif($xyz) {", "\tif($y) {")});
		test.check("a near miss shows the file version", hasInAnyCase(near.errors, "closest line"), near.errors);
		test.check("a near miss points at the differing character", hasInAnyCase(near.errors, "first difference"),
			near.errors);
		// Pasted with the "4:" of ft show or the "4<tab>" of cat -n, and too short for a hint by likeness.
		for(const std::string prefix : {"4:", "4\t"}) {
			const programAnswer numbered = test.ft({"batch", "ws.php"}, {.input = replacing(prefix + "\t}", "}") + END});
			test.check("a line-numbered anchor names the pasted prefix " + Json(prefix).plain(),
				hasInAnyCase(numbered.errors, "line number copied from ft show"), numbered.errors);
		}
	}

	// So that a retry can mend the edits named and need not rebuild the batch from memory.
	void refusalReport(testCase& test) {
		const programAnswer report = checkRefusal(test, "refusal report counts resolved anchors", {.file = "rr1.txt",
			.content = "alpha\nbeta\ngamma\n",
			.payload = replacing("nope-one", "x") + replacing("beta", "BETA") + deleting("nope-two") + END,
			.words = "1 of 3 anchors resolved"});
		test.check("a refused batch says to resend the file with ALL its ops, the resolved ones included",
			hasAll(report.errors, {"resend this file with ALL 3 ops", "the 1 that resolved included"}), report.errors);
		test.check("refusal report lists every miss with its number",
			hasAll(report.errors, {"#1", "nope-one", "#3", "nope-two"}), report.errors);
		test.same("a multi-miss refusal writes nothing", test.read("rr1.txt"), "alpha\nbeta\ngamma\n");

		test.write("rr2.txt", "alpha\nbeta\n");
		const programAnswer single = test.ft({"batch", "rr2.txt"},
			{.input = replacing("alpha", "ALPHA") + replacing("betta", "B") + END});
		test.check("a single miss in a multi-edit batch still counts the rest", single.exit == 2
			&& hasAll(single.errors, {"1 of 2 anchors resolved", "betta"}), single.all());
		test.write("rr3.txt", "alpha\n");
		const programAnswer bare = test.ft({"batch", "rr3.txt"}, {.input = replacing("missing", "x") + END});
		test.check("a single-edit batch keeps the bare message", bare.exit == 2 && bare.complains("anchor not found")
			&& !bare.complains("anchors resolved"), bare.all());
	}

	void diffs(testCase& test) {
		test.write("dry.txt", "keep\n");
		const programAnswer dry = test.ft({"batch", "--dry", "--diff", "dry.txt"}, {.input = replacing("keep", "KEPT")});
		test.same("batch --dry writes nothing", test.read("dry.txt"), "keep\n");
		test.check("batch --dry still shows the diff", dry.says("+KEPT"), dry.output);
		const programAnswer quiet = test.ft({"batch", "dry.txt"}, {.input = replacing("keep", "KEPT")});
		test.check("batch is quiet by default (no diff hunk)", quiet.exit == 0 && !quiet.says("+KEPT")
			&& quiet.says("1 edit"), quiet.all());
		test.write("dry.txt", "keep\n");
		const programAnswer noDiff = test.ft({"batch", "--no-diff", "dry.txt"}, {.input = replacing("keep", "KEPT")});
		test.check("batch --no-diff is still accepted (back-compat, quiet)",
			noDiff.exit == 0 && !noDiff.says("+KEPT"), noDiff.all());

		// Wider context would be read again on every later turn.
		test.write("u1.txt", "line1\nline2\nline3\nline4\nline5\nline6\nline7\nline8\nline9\n");
		const programAnswer context = test.ft({"batch", "--diff", "u1.txt"},
			{.input = replacing("@5", "line5", "EDITED") + END});
		test.check("batch diffs carry the change with one context line",
			hasAll(context.output, {"+EDITED", "-line5", "line4"}) && !context.says("line2"), context.output);
	}

	void protectedFiles(testCase& test) {
		// Renaming works in a folder that can be written, so the file's own permissions have to be looked at.
		test.write("ro.txt", "locked\n", 0444);
		const programAnswer locked = test.ft({"batch", "ro.txt"}, {.input = replacing("locked", "unlocked")});
		test.check("a read-only file is refused, not overwritten", locked.exit == 1 && test.read("ro.txt") == "locked\n",
			locked.all());
		test.check("the read-only refusal says so", hasInAnyCase(locked.errors, "writ"), locked.errors);

		test.write("real2.txt", "a\nb\nc\n");
		test.makeLink(test.pathOf("real2.txt"), "link2.txt");
		const programAnswer linked = test.ft({"batch", "link2.txt"}, {.input = replacing("b", "B") + END});
		test.check("batch through a symlink updates the target",
			test.read("real2.txt") == "a\nB\nc\n" && files::isLink("link2.txt"), linked.all());
	}

	const testGroup GROUP("unit", {{"batch", swaps}, {"batch writes all or nothing", allOrNothing},
		{"batch edits in order", inOrder}, {"batch with ambiguous anchors", ambiguousAnchors},
		{"batch with other whitespace", whitespaceMisses},
		{"batch hints on a miss", hintsOnMisses}, {"batch reports every miss", refusalReport}, {"batch diffs", diffs},
		{"batch on read-only files and links", protectedFiles}});
}
