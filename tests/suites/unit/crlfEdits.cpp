// Edits and searches in files with CRLF line endings, which every command keeps.
#include "batchPayload.h"
#include "testCase.h"

namespace {
	using namespace batchPayload;

	void replaces(testCase& test) {
		test.write("win.txt", "a\r\nold\r\nb\r\n");
		test.ft({"replace", "old", "new", "win.txt"});
		test.same("replace keeps CRLF endings", test.read("win.txt"), "a\r\nnew\r\nb\r\n");
		test.write("anchor.txt", "foo\r\nbar\r\n");
		test.ft({"rereplace", "-m", "foo$", "FOO", "anchor.txt"});
		test.same("rereplace -m dollar anchor matches CRLF lines", test.read("anchor.txt"), "FOO\r\nbar\r\n");
		test.write("mixed.txt", "a\r\nb\n");
		test.ft({"replace", "a", "x", "mixed.txt"});
		test.same("mixed-ending files are left byte-for-byte except the edit", test.read("mixed.txt"), "x\r\nb\n");

		test.write("view.txt", "a\r\nb\r\n");
		const programAnswer found = test.ft({"grep", "a$", "view.txt"});
		test.check("grep dollar anchor matches CRLF lines", found.exit == 0 && found.says("\n1:a"), found.all());
		test.write("over.txt", "a\r\nb\r\n");
		test.ft({"write", "--force", "over.txt"}, {.input = "c\nd\n"});
		test.same("overwriting a CRLF file keeps CRLF", test.read("over.txt"), "c\r\nd\r\n");
	}

	// The payload has LF endings. The lines it adds get those of the file, and a deleted line goes with its own.
	void batches(testCase& test) {
		const std::string colors = "red\r\ngreen\r\nblue\r\n";
		checkEdit(test, "replace --stdin spans CRLF lines with LF search text", {.file = "stdin.txt",
			.before = "one\r\ntwo\r\nthree\r\n", .payload = replacing("one\ntwo", "ONE"), .after = "ONE\r\nthree\r\n"});
		checkEdit(test, "batch delete re works on CRLF lines", {.file = "dropper.txt", .before = "keep\r\ndrop\r\nkeep\r\n",
			.payload = section("delete re", "drop$") + END, .after = "keep\r\nkeep\r\n"});
		checkEdit(test, "batch keeps CRLF on introduced newlines", {.file = "added.txt", .before = colors,
			.payload = replacing("green", "GREEN1\nGREEN2") + deleting("blue") + END, .after = "red\r\nGREEN1\r\nGREEN2\r\n"});
		const programAnswer spanning = checkEdit(test, "batch multi-line replacement lands with CRLF", {.file = "span.txt",
			.before = colors, .payload = replacing("red\ngreen", "RED\nGREEN") + END, .after = "RED\r\nGREEN\r\nblue\r\n"});
		test.check("batch multi-line anchor matches a CRLF file exactly", !spanning.says("ignoring whitespace"),
			spanning.output);
		checkEdit(test, "batch keeps the mixed endings of the lines it does not edit", {.file = "mixed.txt",
			.before = "a\r\nb\r\nc\n", .payload = replacing("a", "A") + END, .after = "A\r\nb\r\nc\n"});

		test.write("w1.txt", "k=1\r\nend\r\n");
		test.write("w2.txt", "k=1\nend\n");
		const programAnswer both = test.ft({"batch", "w1.txt", "w2.txt"}, {.input = replacing("k=1", "k=2")});
		test.check("multi-file batch keeps CRLF in a CRLF file", test.read("w1.txt") == "k=2\r\nend\r\n", both.all());
		test.same("multi-file batch keeps LF in an LF file", test.read("w2.txt"), "k=2\nend\n");
	}

	const testGroup GROUP("unit", {{"CRLF files", replaces}, {"CRLF files in batch", batches}});
}
