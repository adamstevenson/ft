// What ft says beside a rewrite or a diff: which lines stayed, and the charset of a file that is not UTF-8.
#include "editChecks.h"

namespace {
	const std::string KEPT_CHARSET = "kept ISO-8859-1";

	programAnswer rewritten(testCase& test, const std::string& before, const std::string& after) {
		test.write("notes.txt", before);
		return test.ft({"write", "--force", "notes.txt"}, {.input = after});
	}

	void linesKept(testCase& test) {
		const std::string six = "one\ntwo\nthree\nfour\nfive\nsix\n";
		test.answers("a rewrite that only takes lines out counts them", rewritten(test, six, "one\ntwo\nthree\nfour\n"), 0,
			"note: this only took out 2 of the 6 lines the file had. ft batch deletes lines");
		const programAnswer same = rewritten(test, six, six);
		test.same("one that changes nothing says so", same.notes(), Strings{"the content is the same as before"});
		const programAnswer turned = rewritten(test, "one\ntwo\nthree\n", "three\ntwo\none\n");
		test.same("lines in another order are no lines kept", turned.notes(), Strings{});
		test.answers("a changed line is counted as before", rewritten(test, "one\ntwo\nthree\n", "one\ntwo\n3\n"), 0,
			"note: 2 of these 3 lines were already in the file. ft batch on the 1 that changed");
	}

	void charsetKept(testCase& test) {
		const std::string latin = "caf\xE9\nfr\xE8re\n";
		test.answers("text put in the charset of the file is told", rewritten(test, latin, "là\n"), 0, KEPT_CHARSET);
		test.same("and is in it", test.read("notes.txt"), "l\xE0\n");
		const programAnswer bytes = rewritten(test, latin, "l\xE0\n");
		test.check("bytes of the charset are written as they came, without a note", bytes.exit == 0
			&& !bytes.says(KEPT_CHARSET) && test.read("notes.txt") == "l\xE0\n", bytes.all());
		const programAnswer ascii = rewritten(test, latin, "la\n");
		test.check("and so is ASCII", ascii.exit == 0 && !ascii.says(KEPT_CHARSET), ascii.all());
	}

	programAnswer putInLatinFile(testCase& test, const std::string& added) {
		return editChecks::runBatch(test, "caf\xE9\none\n", {{"replace", "one"}, {"with", added}});
	}

	void charsetOfBatches(testCase& test) {
		test.answers("an accent that a batch puts in the charset of the file is told", putInLatinFile(test, "là"),
			0, KEPT_CHARSET);
		test.same("and is in it", test.read("batched.txt"), "caf\xE9\nl\xE0\n");
		const programAnswer ascii = putInLatinFile(test, "two");
		test.check("ASCII is put in without a note", ascii.exit == 0 && !ascii.says(KEPT_CHARSET), ascii.all());
	}

	void diffsOfLatinText(testCase& test) {
		const std::vector<std::pair<Strings, std::string>> edits = {
			{Strings{"replace", "--diff", "é one", "è", "latin.txt"}, ""},
			{Strings{"rereplace", "--diff", "é o.e", "è", "latin.txt"}, ""},
			{Strings{"setlines", "--diff", "latin.txt", "1", "1"}, "cafè\n"}};
		for(const auto& [arguments, input] : edits) {
			test.write("latin.txt", "caf\xE9 one\nna\xEFve two\n");
			const programAnswer shown = test.ft(arguments, {.input = input});
			test.check("the diff of " + arguments[0] + " is UTF-8", shown.exit == 0 && shown.says("-café one\n")
				&& shown.says("cafè\n") && shown.says("naïve two\n"), shown.all());
			test.same("and the file is not", test.read("latin.txt"), "caf\xE8\nna\xEFve two\n");
		}
	}

	void diffNamesTheFile(testCase& test) {
		test.write("naïve.txt", "caf\xE9 one\n");
		const programAnswer shown = test.ft({"replace", "--diff", "one", "two", "naïve.txt"});
		test.check("the name in the diff of a Latin-1 file is as it is", shown.exit == 0
			&& shown.says("--- naïve.txt") && shown.says("+café two\n"), shown.all());
	}

	// More changes than a whole diff is made for.
	void samplesOfLatinText(testCase& test) {
		std::string lines;
		for(int line = 0; line < 600; line++) lines += "caf\xE9\n";
		test.write("many.txt", lines);
		test.answers("the first changes of many are UTF-8 as well",
			test.ft({"replace", "--diff", "caf", "th", "many.txt"}), 0, "-café\n+thé\n");
	}
}

const testGroup GROUP("edit", {{"notes on lines kept", linesKept}, {"notes on the charset", charsetKept},
	{"notes of batches on the charset", charsetOfBatches},
	{"diffs of Latin-1 text", diffsOfLatinText},
	{"the name in a diff", diffNamesTheFile}, {"samples of Latin-1 text", samplesOfLatinText}});
