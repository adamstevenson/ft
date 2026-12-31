// ft secrets comes to an end and hides nothing on the way: pipes and devices, more findings than are shown, files of a
// glob that cannot be read, and files too large to be scanned.
#include "testCase.h"

namespace {
	// In parts, so that no scanner of this repository takes them for secrets.
	const std::string KEY = std::string("AKIA") + "QWERTYUIOPASDFGH";
	const std::string VALUE = std::string("Zq8") + "wLm2Rt5x";
	const std::string DAMAGED_ZIP = "PK\x03\x04 and no more";
	constexpr std::size_t OVER_THE_LIMIT = 16777217;
	constexpr long long SHOWN = 100;

	// Reading a pipe waits for a writer and reading a device never ends, so each run has a limit of time and memory.
	const programOptions LIMITED = {.addressSpaceKilobytes = 1048576, .processorLimit = 5, .timeout = 10};

	std::string possibleSecrets(long long count) {
		return text::repeat("password=" + VALUE + "\n", count);
	}

	void pipesAndDevices(testCase& test) {
		test.write("in/key.txt", "key " + KEY + "\n");
		test.makePipe("in/pipe");
		test.makeLink("in/pipe", "linked");
		test.answers("a named pipe is refused with its kind", test.ft({"secrets", "in/pipe"}, LIMITED), 1,
			"in/pipe is a named pipe, and a file or folder is needed");
		test.answers("and so is a link to one", test.ft({"secrets", "linked"}, LIMITED), 1,
			"linked is a named pipe, and a file or folder is needed");
		test.answers("and a device", test.ft({"secrets", "/dev/zero"}, LIMITED), 1,
			"/dev/zero is a character device, and a file or folder is needed");
		test.answers("a glob passes over a pipe", test.ft({"secrets", "in/*"}, LIMITED), 0,
			"1 likely secret in 1 file; do not share them.\nin/key.txt:1 ");
		test.answers("as a folder does", test.ft({"secrets", "in"}, LIMITED), 0, "1 likely secret in 1 file;");
		test.answers("a pipe that is allowed is passed over too",
			test.ft({"secrets", "--allow", "pipe", "in/pipe", "in/key.txt"}, LIMITED), 0, "1 likely secret in 1 file;");
	}

	void likelyOnesFirst(testCase& test) {
		test.write("in/a.txt", possibleSecrets(SHOWN + 1));
		test.write("in/b.txt", "key " + KEY + "\n");
		const programAnswer mixed = test.ft({"secrets", "in"});
		test.answers("the likely secret comes before the possible ones", mixed, 0,
			"1 likely secret and 101 possible ones in 2 files; do not share them.\nin/b.txt:1 ");
		test.check("the others keep their order", mixed.says("likely\nin/a.txt:1 ") && mixed.says("\nin/a.txt:99 ")
			&& !mixed.says("\nin/a.txt:100 "), mixed.all());
		test.check("none left out is likely", mixed.says("note: 2 more findings (0 likely); scan fewer paths"), mixed.all());

		const Json record = test.ft({"--records", "secrets", "in"}).json();
		const std::string data = record["data"].text();
		test.same("the data holds every finding", text::countOf(data, "\n"), SHOWN + 2);
		test.check("those left out among them", text::startsWith(data, "in/b.txt:1\t")
			&& text::contains(data, "\nin/a.txt:101\t"), data);
		test.check("and the text shown does not", !text::contains(record["output"].text(), "in/a.txt:101"),
			record["output"].text());

		test.write("many/a.txt", text::repeat("key " + KEY + "\n", SHOWN));
		test.write("many/b.txt", "key " + KEY + "\n");
		test.answers("a likely one left out is told", test.ft({"secrets", "many"}), 0,
			"note: 1 more finding (1 likely); scan fewer paths");
		test.same("its file is among those of the answer", test.ft({"--records", "secrets", "many"}).json()["files"],
			Json::list({"many/a.txt", "many/b.txt"}));

		test.write("few.txt", "password=" + VALUE + "\nkey " + KEY + "\n");
		test.answers("findings that are all shown stay as they were met", test.ft({"secrets", "few.txt"}), 0,
			"do not share them.\nfew.txt:1 ");
	}

	void unreadableOfAGlob(testCase& test) {
		test.write("in/a.txt", "key " + KEY + "\n");
		test.write("in/m.zip", DAMAGED_ZIP);
		test.write("in/z.txt", "key " + KEY + "\n");
		const programAnswer globbed = test.ft({"secrets", "in/*"});
		test.answers("a file of a glob that cannot be read hides no other", globbed, 0, "2 likely secrets in 2 files;");
		test.check("both are listed", globbed.says("\nin/a.txt:1 ") && globbed.says("\nin/z.txt:1 "), globbed.all());
		test.check("and it is named", globbed.verdict().find("could not be read whole: ") != text::npos
			&& text::contains(globbed.verdict(), "in/m.zip"), globbed.all());
		test.answers("given by name it fails", test.ft({"secrets", "in/a.txt", "in/m.zip"}), 1, "in/m.zip");
		test.answers("after a glob that matches it too", test.ft({"secrets", "in/*", "in/m.zip"}), 1, "in/m.zip");
	}

	void tooLarge(testCase& test) {
		const std::string content(OVER_THE_LIMIT, 'x');
		test.write("in/big.log", content);
		test.write("in/other.log", content);
		test.write("in/small.txt", "nothing\n");
		test.answers("files over the limit are named", test.ft({"secrets", "in/big.log", "in/other.log", "in/small.txt"}), 2,
			"no secrets found in 1 file (2 files over 16MB skipped: in/big.log, in/other.log)");
	}

	const testGroup GROUP("search", {{"secrets in pipes and devices", pipesAndDevices},
		{"likely secrets first", likelyOnesFirst}, {"a glob with a file that cannot be read", unreadableOfAGlob},
		{"files too large to scan for secrets", tooLarge}});
}
