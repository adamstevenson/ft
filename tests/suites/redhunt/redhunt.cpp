// An adversarial round against @line hints, the blank line a delete takes with it, and the two together. Each case
// states the behaviour that is right; a failure here is a bug found.
#include "testCase.h"

namespace {
	const std::string B = "@@ft-redhunt-9x8y7z@@";

	std::string replacing(const std::string& anchor, const std::string& with) {
		return B + " replace\n" + anchor + "\n" + B + " with\n" + with + "\n";
	}

	std::string replacingAt(int line, const std::string& anchor, const std::string& with) {
		return B + " replace @" + std::to_string(line) + "\n" + anchor + "\n" + B + " with\n" + with + "\n";
	}

	std::string deleting(const std::string& anchor) {
		return B + " delete\n" + anchor + "\n";
	}

	programAnswer batch(testCase& test, const Strings& files, const std::string& edits) {
		Strings arguments = files;
		arguments.insert(arguments.begin(), "batch");
		return test.ft(arguments, {.input = edits + B + "\n"});
	}

	// Whether the edits are made and leave the file so.
	void checkLeft(testCase& test, const std::string& label, const std::string& file, const std::string& edits,
		const std::string& left) {
		const programAnswer answer = batch(test, {file}, edits);
		test.check(label, answer.exit == 0 && test.read(file) == left, answer.all() + test.read(file));
	}

	void blankLinesTaken(testCase& test) {
		// The delete takes the blank line below it once the overlaps have been looked for. An edit anchored on that line is
		// then to refuse the batch, never to mangle the file.
		const std::string before = "top\n\nDEL\n\nC\nz\n";
		test.write("rh1.txt", before);
		const programAnswer answer = batch(test, {"rh1.txt"}, deleting("DEL") + replacing("\nC", "\nC2"));
		const std::string left = test.read("rh1.txt");
		const bool isRefused = answer.exit == 2 && left == before;
		test.check("absorption never overlaps another edit silently",
			isRefused || (answer.exit == 0 && left == "top\n\nC2\nz\n"), answer.all() + left);
		test.write("rh8.txt", "top\n\nB\n\nC\n\nz\n");
		checkLeft(test, "two absorbing deletes stay independent", "rh8.txt", deleting("B") + deleting("C"), "top\n\nz\n");
		test.write("rh9.txt", "DEL\n\nkeep\n");
		checkLeft(test, "top-of-file delete leaves the following blank alone", "rh9.txt", deleting("DEL"), "\nkeep\n");
	}

	void theWindowOfAHint(testCase& test) {
		test.write("rh2.txt", "q\nb\nc\nd\ne\nf\ng\nq\nz\n");
		checkLeft(test, "a match exactly at hint+3 is inside the window", "rh2.txt", replacingAt(5, "q", "Q"),
			"q\nb\nc\nd\ne\nf\ng\nQ\nz\n");
		test.write("rh3.txt", "q\nb\nc\nd\ne\nf\ng\nh\nq\nz\n");
		const programAnswer outside = batch(test, {"rh3.txt"}, replacingAt(5, "q", "Q"));
		test.check("matches at hint-4 and hint+4 are both outside", outside.exit == 2 && outside.complains("none within"),
			outside.all());
		test.write("rh10.txt", "hit\nb\nc\n");
		checkLeft(test, "a hint at line 1 works with its window floor below 1", "rh10.txt", replacingAt(1, "hit", "HIT"),
			"HIT\nb\nc\n");
		test.write("rh5.txt", "a\nb\n");
		const programAnswer noLine = batch(test, {"rh5.txt"}, replacingAt(0, "a", "A"));
		test.check("@0 is refused as a bad line hint", noLine.exit == 1 && noLine.complains("line hint"), noLine.all());
	}

	// It is as good to refuse such a hint as to follow it.
	void aHintBeyondTheSitesKept(testCase& test) {
		test.write("rh4.txt", text::repeat("dup\n", 1500));
		const programAnswer answer = batch(test, {"rh4.txt"}, replacingAt(1200, "dup", "DUP"));
		const Strings lines = text::split("\n", test.read("rh4.txt"));
		test.check("a hint beyond the 1000-site cap never edits the wrong line",
			answer.exit == 2 || (answer.exit == 0 && lines[1199] == "DUP" && lines[0] == "dup"), answer.all());
	}

	void hintsWithOtherThings(testCase& test) {
		// The second "end" is far outside the window of the first, so @12 names one.
		test.write("rh6.txt", "top\r\n\r\nmid\r\nbody\r\n\r\nend\r\np1\r\np2\r\np3\r\np4\r\np5\r\nend\r\n");
		checkLeft(test, "CRLF: hint + absorption edit the right lines and keep CRLF", "rh6.txt",
			B + " delete @3\nmid\nbody\n" + replacingAt(12, "end", "END"),
			"top\r\n\r\nend\r\np1\r\np2\r\np3\r\np4\r\np5\r\nEND\r\n");
		test.write("rh7.txt", "\tx = 1;\na\nb\nc\nd\ne\nf\n\tx = 1;\nz\n");
		checkLeft(test, "a loose (re-indented) match obeys the hint window", "rh7.txt", replacingAt(8, "x = 1;", "x = 2;"),
			"\tx = 1;\na\nb\nc\nd\ne\nf\n\tx = 2;\nz\n");
		test.write("rhA.txt", "one\ntwo\nMARK\nfour\n");
		test.write("rhB.txt", text::repeat("pad\n", 30) + "MARK\nend\n");
		const programAnswer both = batch(test, {"rhA.txt", "rhB.txt"}, replacingAt(3, "MARK", "HIT"));
		test.check("per-file hint resolution with unique-outside fallback", both.exit == 0
			&& text::contains(test.read("rhA.txt"), "HIT") && text::contains(test.read("rhB.txt"), "HIT")
			&& both.says("outside"), both.all());
	}

	const testGroup GROUP("redhunt", {{"blank lines taken", blankLinesTaken}, {"the window of a hint", theWindowOfAHint},
		{"a hint beyond the sites kept", aHintBeyondTheSitesKept}, {"hints with other things", hintsWithOtherThings}});
}
