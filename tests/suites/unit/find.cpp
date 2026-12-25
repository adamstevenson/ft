// ft find: by name, size, age and type, what it skips, and how it sums up what it found.
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"
#include "wallClock.h"

namespace {
	constexpr long long TEN_DAYS = 10 * 86400;

	void writeTree(testCase& test) {
		test.write("find/a.php", text::repeat("a", 100));
		test.write("find/b.php", text::repeat("b", 200));
		test.write("find/sub/c.php", text::repeat("c", 300));
		test.write("find/d.js", text::repeat("d", 400));
		test.write("find/big.log", text::repeat("l", 2 * 1024 * 1024));
		test.write("find/node_modules/pkg/e.js", "e");
		test.write("find/.git/config", "g");
		test.setTime("find/b.php", wallClock::now() - TEN_DAYS);
	}

	void summary(testCase& test) {
		writeTree(test);
		const programAnswer named = test.ft({"--relative-to", test.folder(), "find", "--name", "*.php", test.pathOf("find")},
			{.folder = "/"});
		test.check("find lists matching paths, skipping node_modules", named.exit == 0
			&& regex::matches("~^\\s+100\\s+\\S+ \\S+\\s+find/a\\.php$~m", named.output) && named.says("find/sub/c.php")
			&& !named.says("node_modules/pkg"), named.all());
		test.check("find starts with a summary by extension and total size",
			regex::matches("~^3 files, 600 bytes; by extension: \\.php 3 \\(600 bytes\\)~", named.output), named.output);
		const programAnswer all = test.ft({"find", "find"});
		test.check("find gives a total of a megabyte or more in bytes with its rounded size beside it",
			regex::matches("~^5 files, 1 folder, 2098152 bytes \\(2MB\\); by extension: \\.php 3 \\(600 bytes\\), "
				"\\.log 1 \\(2097152 bytes, 2MB\\), \\.js 1 \\(400 bytes\\)$~m", all.output)
			&& regex::matches("~^ 2097152  \\S+ \\S+  find/big\\.log$~m", all.output), all.all());
		test.check("find says what it skipped and how to search it", all.says("node_modules") && all.says("all=true"),
			all.output);
		const programAnswer capped = test.ft({"find", "--limit", "2", "find"});
		test.check("find --limit caps the paths but the summary counts every match", capped.says("more; raise limit")
			&& regex::matches("~^5 files, 1 folder~", capped.output), capped.all());
		const recordedCall record = recordedCall::of(test, {"find", "--name", "*.php", test.pathOf("find")}, {.folder = "/"});
		test.check("find --records data is path TAB bytes per match, and every file is named",
			record.data == test.pathOf("find/a.php") + "\t100\n" + test.pathOf("find/b.php") + "\t200\n"
				+ test.pathOf("find/sub/c.php") + "\t300\n"
			&& record.files.size() == 3, record.printed);
	}

	void chosen(testCase& test) {
		writeTree(test);
		const programAnswer large = test.ft({"find", "--size", "+1M", "find"});
		test.check("find --size +1M finds only the big file", large.exit == 0 && large.says("find/big.log")
			&& !large.says("a.php"), large.all());
		const programAnswer small = test.ft({"find", "--size", "-150", "--type", "f", "find"});
		test.check("find --size -150 finds the small files", small.says("find/a.php") && !small.says("b.php"), small.all());
		const programAnswer old = test.ft({"find", "--older", "5d", "find"});
		test.check("find --older finds what has not changed since", old.says("find/b.php") && !old.says("a.php"), old.all());
		const programAnswer recent = test.ft({"find", "--newer", "1d", "--name", "*.php", "find"});
		test.check("find --newer finds what changed since", recent.says("find/a.php") && !recent.says("b.php"), recent.all());
		const programAnswer folders = test.ft({"find", "--type", "d", "find"});
		const programAnswer spelled = test.ft({"find", "--type", "folder", "find"});
		test.check("find --type folder means d", spelled.exit == 0 && spelled.output == folders.output, spelled.all());
		test.check("find --type d lists folders", folders.exit == 0 && regex::matches("~find/sub/$~m", folders.output)
			&& !folders.says("a.php"), folders.all());
		const programAnswer everywhere = test.ft({"find", "--all", "--name", "*.js", "find"});
		test.check("find --all searches node_modules too", everywhere.says("find/node_modules/pkg/e.js"), everywhere.all());
	}

	void nothingFound(testCase& test) {
		writeTree(test);
		test.write("du/kept.txt", "kept\n");
		const programAnswer none = test.ft({"find", "--name", "*.zzz", "find", "du"});
		test.check("find with no match answers in a sentence, exit 2", none.exit == 2
			&& text::startsWith(none.output, "nothing under find/, du/ matches"), none.all());
		const programAnswer exact = test.ft({"find", "--size", "10M", "find"});
		test.check("find takes a size without + or - as exactly that many bytes, as find -size does", exact.exit == 2
			&& exact.says("size 10M (exactly 10485760 bytes)"), exact.all());
		const programAnswer unread = test.ft({"find", "--size", "+ten", "find"});
		test.check("find refuses a size it cannot read and shows find's form", unread.exit == 1 && unread.complains("4096c"),
			unread.errors);
	}

	void crowdedFolder(testCase& test) {
		for(int index = 0; index < 60; index++) {
			test.write(text::format("crowdfind/thumbs/t-%02d.jpg", index), text::repeat("x", 10));
		}
		test.write("crowdfind/big.bin", text::repeat("b", 100));
		const programAnswer run = test.ft({"find", "crowdfind"});
		test.check("find shows a folder of more than 50 matches as one row in place of its own", run.exit == 0
			&& regex::matches("~^\\s+600\\s+\\S+ \\S+\\s+crowdfind/thumbs/ \\(60 files\\)$~m", run.output)
			&& !run.says("t-01.jpg") && !regex::matches("~crowdfind/thumbs/$~m", run.output)
			&& run.says("crowdfind/big.bin"), run.all());
		test.check("find still counts every match and notes how to list the collapsed folder",
			regex::matches("~^61 files, 1 folder, 700 bytes~", run.output)
			&& run.says("note: crowdfind/thumbs/ (60 files, largest 10 bytes) is one row; "
				"paths=[\"crowdfind/thumbs\"] lists it"), run.output);
		const programAnswer pictures = test.ft({"find", "--name", "*.jpg", "crowdfind"});
		test.check("find does not collapse a folder that holds every match", text::countOf(pictures.output, ".jpg") >= 60,
			pictures.output);
	}

	const testGroup GROUP("unit", {{"find summed up", summary}, {"find by size, age and type", chosen},
		{"find of nothing", nothingFound}, {"find in a crowded folder", crowdedFolder}});
}
