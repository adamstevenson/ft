// Answers about copies, checksums, charsets, repositories and test runs that were once wrong.
#include "files.h"
#include "hash.h"
#include "startedProgram.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void hardLinks(testCase& test) {
		test.write("copies/one", "same bytes");
		::link("copies/one", "copies/linked");
		test.answers("hard links are no copies", test.ft({"hash", "--compare", "copies"}), 0,
			"1 duplicate group, 0 bytes reclaimable by keeping one of each (hard links take no space of their own)");
		test.write("copies/two", "same bytes");
		test.answers("a copy beside hard links", test.ft({"hash", "--compare", "copies"}), 0,
			"1 duplicate group, 10 bytes reclaimable");
		test.answers("hard links are named", test.ft({"hash", "copies"}), 0,
			"; of these, copies/linked, copies/one are hard links, the names of one file");
	}

	void closedFolders(testCase& test) {
		if(::getuid() == 0) return;
		test.write("one", "same bytes");
		test.write("shut/file", "x");
		test.makeFolder("shut", 0);
		test.answers("a file behind a closed folder may exist", test.ft({"hash", "shut/file", "one"}), 0,
			"shut/file (no access to its folder)");
		test.write("partly/a", "same");
		test.makeFolder("partly/shut", 0);
		test.answers("hash names a folder it could not read", test.ft({"hash", "--compare", "partly"}), 0,
			"note: could not read partly/shut/ (mode 0000");
		test.answers("also where it found nothing", test.ft({"hash", "partly/shut"}), 2,
			"; could not read partly/shut/ (mode 0000");
	}

	void leftOutOfHashes(testCase& test) {
		test.write("bulky/a", "same");
		test.write("bulky/node_modules/b", "same");
		test.answers("hash names a folder it skipped", test.ft({"hash", "--compare", "bulky"}), 0,
			"note: skipped bulky/node_modules; all=true hashes them");
		test.makePipe("pipe");
		test.answers("and what is no file", test.ft({"hash", "bulky/a", "/dev/null", "pipe"}), 0,
			"note: not hashed: /dev/null (character device), pipe (named pipe)");
		test.answers("which alone is nothing to hash", test.ft({"hash", "pipe"}), 2, "not a file: pipe (named pipe)");
		test.makeLink("bulky", "shortcut");
		test.answers("beside a link too", test.ft({"hash", "pipe", "shortcut"}), 2, "not a file: pipe (named pipe)");
		for(int number = 0; number < 510; number++) {
			test.write("many/folder" + std::to_string(number) + "/file", std::to_string(number));
		}
		test.answers("the files left out of a comparison are counted to 500",
			test.ft({"hash", "many/folder0/file", "many/folder1/file"}), 0,
			"only the 2 files given were compared; over 500 more files under " + test.folder() + "/many were not");
	}

	void manifests(testCase& test) {
		test.write("sums/one.txt", "one");
		test.write("sums/two.txt", "two");
		test.write("sums/list", hash::ofText("one", "sha256") + "  one.txt\n");
		test.write("old/epoch.txt", "four");
		test.answers("a manifest is checked with its own folder beside it",
			test.ft({"hash", "--check", "sums/list", "sums"}), 0, "checked 1 file against sums/list: all OK");
		test.answers("but not with a folder it is not in", test.ft({"hash", "--check", "sums/list", "old"}), 1,
			"which is not in old");
		test.write("sums/we\\ird\r", "one");
		test.write("sums/tagged", R"(\SHA256 (we\\ird\r) = )" + hash::ofText("other", "sha256") + "\n");
		test.answers("a tagged line of an escaped name is checked", test.ft({"hash", "--check", "sums/tagged"}), 2,
			"checked 1 file against sums/tagged: 1 FAILED");
	}

	void givenDigests(testCase& test) {
		test.write("sums/one.txt", "one");
		test.write("sums/two.txt", "two");
		test.write("sums/list", "three");
		const std::string md5 = hash::ofText("one", "md5");
		test.answers("a digest is compared with a file", test.ft({"hash", "--check", md5, "sums/one.txt"}), 0,
			"OK: the md5 of sums/one.txt is the digest given");
		test.answers("and is told from another",
			test.ft({"hash", "--check", hash::ofText("one", "sha1"), "sums/two.txt"}), 2,
			"FAILED: the sha1 of sums/two.txt is NOT the digest given\n" + hash::ofText("two", "sha1") + "  sums/two.txt");
		test.answers("and is looked for among several",
			test.ft({"hash", "--check", hash::ofText("two", "sha256"), "sums"}), 0,
			"the sha256 given is that of 1 of 3 files: sums/two.txt");
		test.answers("and compared with a text", test.ft({"hash", "--check", text::upper(md5), "--text", "one"}), 0,
			"OK: the md5 of the text given is the digest given");
		test.answers("a digest of another length than the algorithm asked for is refused",
			test.ft({"hash", "--check", md5, "--algorithm", "sha256", "sums/one.txt"}), 1,
			"check is a md5 digest by its length");
	}

	void guessedCharsets(testCase& test) {
		test.write("menu.txt", "th\xE9\n");
		const programAnswer guessed = test.ft({"encoding", "--to-utf8", "menu.txt"});
		test.answers("a guessed charset is no reason to convert", guessed, 1,
			"the charset is a guess for menu.txt (Latin-1). ft reads such a file as it is");
		test.answers("and converting is said to rewrite the file", guessed, 1, "to_utf8 rewrites the file on disk");
		test.answers("decode names the way for a charset", test.ft({"decode", "--as", "latin1", "--file", "menu.txt"}), 1,
			"'latin1' is a charset; ft reads such a file as it is");
		test.answers("and for a text in one", test.ft({"decode", "--file", "menu.txt"}), 2,
			"this is plain text in a charset other than UTF-8");
	}

	struct damagedText {
		// '' for the one ft finds.
		std::string charset;
		std::string content;
		std::string words;
	};

	void damagedTexts(testCase& test) {
		const std::string sound = "\uFEFFsound\n";
		const std::vector<damagedText> texts = {
			{"utf-8", "caf\u00E9 caf\xE9\n", "0xE9 at 1:9 is no character of UTF-8"},
			{"", "caf\u00E9 \u00E9t\u00E9 \xE9\n", "0xE9 at 1:10 is no character of UTF-8"},
			{"ascii", "one\ncaf\xE9\n", "0xE9 at 2:4 is no character of ASCII"},
			{"sjis", "\x82\xA0r\xE9\n", "0xE9 at 1:3 is no character of Shift_JIS"},
			{"", std::string("\xFF\xFEh\0i\0\0\xD8x\0", 10), "0x00 0xD8 at 1:3 is no character of UTF-16LE"},
			{"", std::string("\xFE\xFF\0h\0", 5), "0x00 at 1:2 is no character of UTF-16BE"},
		};
		for(const damagedText& damaged : texts) {
			test.write("damaged.txt", damaged.content);
			test.write("sound.txt", sound);
			Strings arguments = {"encoding", "--to-utf8"};
			if(!damaged.charset.empty()) arguments.insert(arguments.end(), {"--from", damaged.charset});
			arguments.insert(arguments.end(), {"sound.txt", "damaged.txt"});
			test.answers("a byte that is no character is refused: " + damaged.words, test.ft(arguments), 1,
				"characters would be lost in damaged.txt (" + damaged.words + "); nothing was converted");
			test.same("and no file is written", Json::list({test.read("damaged.txt"), test.read("sound.txt")}),
				Json::list({damaged.content, sound}));
		}
	}

	void convertedTexts(testCase& test) {
		test.write("dos.txt", "caf\xE9 \x81");
		test.ft({"encoding", "--to-utf8", "--from", "windows-1252", "dos.txt"});
		test.same("a byte Windows-1252 leaves undefined is kept", test.read("dos.txt"), "caf\u00E9 \xC2\x81");
		test.write("hanoi.txt", "\xE9 la");
		test.ft({"encoding", "--to-utf8", "--from", "cp1258", "hanoi.txt"});
		test.same("the last letter is kept in a charset that may write its accent after it", test.read("hanoi.txt"),
			"\u00E9 la");
	}

	void upstreams(testCase& test) {
		const std::string git = "git -c user.name=t -c user.email=t@t -c init.defaultBranch=main ";
		programAnswer::ofShell(git + "init -q --bare origin.git && " + git + "init -q work && " + git
			+ "-C work commit -q --allow-empty -m one && " + git + "-C work remote add origin ../origin.git && " + git
			+ "-C work push -q -u origin main");
		test.answers("an upstream that is there", test.ft({"git_status", "work"}), 0, "on main, up to date with origin/main");
		programAnswer::ofShell(git + "-C work update-ref -d refs/remotes/origin/main");
		test.answers("an upstream that is gone", test.ft({"git_status", "work"}), 0,
			"on main, its upstream origin/main is gone");
	}

	// ft test of a program that prints this.
	programAnswer runOf(testCase& test, const std::string& output, int exit = 0) {
		test.write("output.txt", output);
		return test.ft({"test", "sh", "-c", "cat output.txt; exit " + std::to_string(exit)});
	}

	void testRuns(testCase& test) {
		test.answers("two PHPUnit runs are added up", runOf(test, "OK (5 tests, 5 assertions)\n\nThere was 1 failure:\n\n"
			"1) MailTest::testSends\nFailed asserting that false is true.\n\nFAILURES!\n"
			"Tests: 10, Assertions: 12, Failures: 1.\n", 1), 2, "14 passed, 1 failed");
		const std::string cutShort = "1..3\nok 1 - first\n";
		test.answers("a TAP run that ends before its plan", runOf(test, cutShort), 2, "1 passed, 2 failed");
		test.answers("the tests that did not run are named", runOf(test, cutShort), 2,
			"2 of the 3 tests planned did not run");
		test.answers("two TAP runs that kept their plans",
			runOf(test, "1..2\nok 1 - a\nok 2 - b\n# pass 2\n# fail 0\n1..1\nok 1 - c\n# pass 1\n# fail 0\n"), 0, "passed");
		test.answers("a TAP run that kept its plan", runOf(test, "1..2\nok 1 - first\nok 2 - second # SKIP later\n"), 0,
			"all 1 passed, 1 skipped");
	}

	const testGroup GROUP("data", {{"hard links", hardLinks}, {"closed folders", closedFolders},
		{"what a hash leaves out", leftOutOfHashes}, {"manifests", manifests}, {"digests given", givenDigests},
		{"guessed charsets", guessedCharsets}, {"damaged texts", damagedTexts}, {"converted texts", convertedTexts},
		{"upstreams", upstreams}, {"test runs", testRuns}});
}
