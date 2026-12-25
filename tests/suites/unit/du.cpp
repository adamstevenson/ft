// ft du: what a folder holds, where most of it is, and what changed lately.
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"
#include "wallClock.h"

namespace {
	constexpr long long TEN_DAYS = 10 * 86400;

	// All but small/new.txt is ten days old.
	void writeTree(testCase& test) {
		test.write("du/big/large.bin", text::repeat("x", 300 * 1024));
		test.write("du/big/a.txt", text::repeat("a", 100));
		test.write("du/big/b.txt", text::repeat("b", 100));
		test.write("du/top.bin", text::repeat("t", 50 * 1024));
		test.write("du/.git/objects/pack", text::repeat("g", 1024 * 1024));
		for(const std::string& old : Strings{"big/large.bin", "big/a.txt", "big/b.txt", "top.bin"}) {
			test.setTime("du/" + old, wallClock::now() - TEN_DAYS);
		}
		test.write("du/small/new.txt", text::repeat("n", 10));
	}

	void folder(testCase& test) {
		writeTree(test);
		const programAnswer run = test.ft({"--relative-to", test.folder(), "du", test.pathOf("du")}, {.folder = "/"});
		test.check("du says the total, the file count and where most of it is in its first line", run.exit == 0
			&& run.verdict() == "358610 bytes in 5 files under du/ (2 folders); 86% in big/", run.all());
		test.check("du ranks the entries of the folder with share and file count",
			regex::matches("~^\\s+307400\\s+86%\\s+3 files\\s+du/big/$~m", run.output)
			&& regex::matches("~^\\s+51200\\s+14%\\s+1 file\\s+du/top\\.bin$~m", run.output), run.output);
		test.check("du lists the largest files anywhere beneath",
			regex::matches("~largest files:\\n\\s+307200\\s+86%\\s+du/big/large\\.bin\\n~", run.output), run.output);
		test.check("du skips .git and says how to count it", run.says("du/.git") && run.says("all=true"), run.output);
		const programAnswer all = test.ft({"du", "--all", "du"});
		test.check("du --all counts .git too", all.exit == 0 && all.says("in 6 files"), all.output);
		const programAnswer capped = test.ft({"du", "--limit", "1", "du"});
		test.check("du --limit caps each list and says how many more", text::countOf(capped.output, "note: 2 more") == 1
			&& text::countOf(capped.output, "note: 4 more") == 1, capped.output);
		const programAnswer missing = test.ft({"du", "du/nothing"});
		test.check("du of a missing path is an error that names it", missing.exit == 1 && missing.complains("du/nothing"),
			missing.errors);
	}

	void changedSince(testCase& test) {
		writeTree(test);
		const programAnswer lately = test.ft({"du", "--newer", "1d", "du"});
		test.check("du --newer counts only what changed since then, against the whole", lately.exit == 0
			&& regex::matches("~^10 bytes in 1 file changed since .* under du/, of 358610 bytes in 5 files; 100% in small/~",
				lately.output), lately.all());
		const programAnswer nothing = test.ft({"du", "--newer", "1h", "du/big"});
		test.check("du --newer with nothing changed answers in a sentence, exit 2", nothing.exit == 2
			&& nothing.says("nothing under du/big/ changed since"), nothing.all());
	}

	void severalFolders(testCase& test) {
		test.write("data/media/f", text::repeat("x", 300));
		test.write("data/cache/f", text::repeat("x", 100));
		const programAnswer siblings = test.ft({"du", "data/media", "data/cache"});
		test.check("du of folders in one folder names each by its own name, as it does the entries of one folder",
			siblings.says("; 75% in media/") && regex::matches("~^\\s+100\\s+25%\\s+1 file\\s+cache/$~m", siblings.output),
			siblings.all());
		test.write("other/f", "x");
		const programAnswer apart = test.ft({"du", "data/media", "other"});
		test.check("... and folders in different folders by their paths", apart.says("in data/media/"), apart.output);
	}

	void records(testCase& test) {
		writeTree(test);
		const recordedCall record = recordedCall::of(test, {"du", test.pathOf("du")}, {.folder = "/"});
		test.check("du --records data is path TAB bytes TAB files per entry, the sentence left out", record.exit == 0
			&& text::startsWith(record.data, test.pathOf("du/big") + "\t307400\t3\n") && !text::contains(record.data, "KB")
			&& text::isOneOf(test.pathOf("du/big/large.bin"), record.files), record.printed);
	}

	const testGroup GROUP("unit", {{"du of a folder", folder}, {"du of what changed", changedSince},
		{"du of several folders", severalFolders}, {"du records", records}});
}
