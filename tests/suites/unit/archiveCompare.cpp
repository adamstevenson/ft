// ft archive compare: what differs between two archives, of one format or of two.
#include "regex.h"
#include "testArchives.h"
#include "testCase.h"

#include <map>

namespace {
	using namedTexts = std::map<std::string, std::string>;

	const namedTexts RELEASE = {{"README", "version 1.4\n"}, {"bin/run", "#!/bin/sh\n"}, {"bin/stop", "stop\n"},
		{"lib/a.php", "same\n"}, {"lib/B.php", "old\n"}, {"lib/gone.php", "gone\n"}};

	void writeFolder(testCase& test, const std::string& folder, const namedTexts& files, const namedTexts& links) {
		for(const auto& [name, content] : files) test.write(folder + "/" + name, content, 0644);
		for(const auto& [name, target] : links) test.makeLink(target, folder + "/" + name);
	}

	void writeRelease(testCase& test, const std::string& folder) {
		writeFolder(test, folder, RELEASE, {{"current", "lib/a.php"}, {"stay", "README"}});
		test.write(folder + "/bin/run", RELEASE.at("bin/run"), 0755);
	}

	void packTwoReleases(testCase& test) {
		writeRelease(test, "app-1.4");
		writeFolder(test, "app-1.5", {{"README", "version 1.5\n"}, {"lib/a.php", "same\n"}, {"lib/B.php", "old\n"},
			{"lib/new.php", "new\n"}, {"lib/Zed.php", "zed\n"}, {"docs/guide.txt", "guide\n"}},
			{{"current", "lib/B.php"}, {"stay", "README"}, {"latest", "README"}});
		test.write("app-1.5/bin/run", "#!/bin/sh\n", 0750);
		test.write("app-1.5/bin/stop", "stopped\n", 0755);
		test.setTime("app-1.5/lib/a.php", 1700000000);
		test.ft({"archive", "create", "app-1.4.tar.gz", "app-1.4"});
		test.ft({"archive", "create", "app-1.5.tar.xz", "app-1.5"});
	}

	// Files put straight into a zip, with no folder entries and no unix modes.
	void writeBareZip(const std::string& path, const namedTexts& files) {
		std::vector<testArchives::zipMember> members;
		for(const auto& [name, content] : files) members.push_back({.name = name, .content = content});
		testArchives::writeZip(path, members);
	}

	void writeOneZip() {
		writeBareZip("one.zip", {{"app/a.txt", "a1\n"}, {"app/b.txt", "b\n"}});
	}

	std::string oneTar() {
		return testArchives::tarBlocks({.name = "app/", .kind = '5'})
			+ testArchives::tarBlocks({.name = "./app/a.txt", .content = "a1\n"})
			+ testArchives::tarBlocks({.name = "app/b.txt", .content = "b\n"}) + testArchives::tarEnd();
	}

	programAnswer compared(const testCase& test, const std::string& first, const std::string& second) {
		return test.ft({"archive", "compare", first, second});
	}

	void twoFormats(testCase& test) {
		packTwoReleases(test);
		const programAnswer whole = compared(test, "app-1.4.tar.gz", "app-1.5.tar.xz");
		const std::string expected = "app-1.4.tar.gz and app-1.5.tar.xz differ: 2 files whose content changed;"
			" 1 file whose mode alone changed; 1 link whose target changed; 3 files, 1 link, 1 folder only in app-1.5.tar.xz;"
			" 1 file only in app-1.4.tar.gz; unchanged: 2 files, 1 link, 2 folders\n"
			"paths are relative to the top folders app-1.4/ and app-1.5/\n"
			"2 files whose content changed:\n  README\n  bin/stop  (mode too: rw-r--r-- 644 → rwxr-xr-x 755)\n"
			"1 file whose mode alone changed:\n  bin/run  rwxr-xr-x 755 → rwxr-x--- 750\n"
			"1 link whose target changed:\n  current  -> lib/a.php, now -> lib/B.php\n"
			"3 files only in app-1.5.tar.xz:\n  docs/guide.txt\n  lib/Zed.php\n  lib/new.php\n"
			"1 link only in app-1.5.tar.xz:\n  latest -> README\n"
			"1 folder only in app-1.5.tar.xz:\n  docs/\n"
			"1 file only in app-1.4.tar.gz:\n  lib/gone.php\n";
		test.check("archive compare counts what differs between two formats, then lists it in byte order, the version-named"
			" top folders left out", whole.exit == 0 && whole.output == expected, whole.all());

		const programAnswer recorded = test.ft({"--records", "archive", "compare", "app-1.4.tar.gz", "app-1.5.tar.xz"});
		const std::string data = recorded.json()["data"].text();
		test.check("archive compare --records hands on name TAB what differs, one row per member",
			text::startsWith(data, "README\tfile content changed\nbin/stop\tfile content changed\nbin/run\tfile mode changed\n"
				"current\tlink target changed\ndocs/guide.txt\tfile only in second\n")
			&& regex::matches(R"(~latest\tlink only in second\ndocs/\tfolder only in second\n)"
				R"(lib/gone\.php\tfile only in first\n\z~)",
				data), recorded.output);

		const programAnswer limited = test.ft({"archive", "--limit", "3", "compare", "app-1.4.tar.gz", "app-1.5.tar.xz"});
		test.check("archive compare lists up to limit, its counts still whole, and says how many more",
			limited.says("3 files, 1 link, 1 folder only in app-1.5.tar.xz")
			&& text::endsWith(limited.output, "  bin/run  rwxr-xr-x 755 → rwxr-x--- 750\n"
				"note: 7 more differences; pass limit to list them\n"), limited.output);
	}

	void sameContent(testCase& test) {
		writeRelease(test, "app-1.4");
		writeRelease(test, "app-1.4.1");
		test.ft({"archive", "create", "app-1.4.tar.gz", "app-1.4"});
		test.ft({"archive", "create", "app-1.4.zip", "app-1.4"});
		test.ft({"archive", "create", "app-1.4.1.zip", "app-1.4.1"});
		const programAnswer itself = compared(test, "app-1.4.tar.gz", "app-1.4.tar.gz");
		test.check("archive compare of identical archives exits 2 and says what they both hold",
			itself.exit == 2 && itself.output
				== "app-1.4.tar.gz and app-1.4.tar.gz hold the same: 6 files, 2 links, 3 folders, all unchanged\n", itself.all());
		const programAnswer formats = compared(test, "app-1.4.tar.gz", "app-1.4.zip");
		test.check("archive compare finds a .tar.gz and a .zip of one folder the same", formats.exit == 2
			&& text::startsWith(formats.output, "app-1.4.tar.gz and app-1.4.zip hold the same: 6 files, 2 links, 3 folders"),
			formats.all());
		const programAnswer folders = compared(test, "app-1.4.zip", "app-1.4.1.zip");
		test.check("archive compare says when only the top folder names differ",
			folders.exit == 2 && folders.output == "app-1.4.zip and app-1.4.1.zip hold the same: 6 files, 2 links, 2 folders,"
				" all unchanged (under the top folders app-1.4/ and app-1.4.1/)\n", folders.all());
	}

	void topFolders(testCase& test) {
		writeOneZip();
		writeBareZip("two.zip", {{"app/a.txt", "a2\n"}, {"app/b.txt", "b\n"}});
		writeBareZip("several.zip", {{"app-2/a.txt", "a1\n"}, {"extra/b.txt", "b\n"}});
		const programAnswer changed = compared(test, "one.zip", "two.zip");
		test.check("archive compare finds content changed at an equal size, and leaves a shared top folder in the paths",
			changed.exit == 0 && changed.output == "one.zip and two.zip differ: 1 file whose content changed; unchanged: 1 file"
				"\n1 file whose content changed:\n  app/a.txt\n", changed.all());
		const programAnswer apart = compared(test, "one.zip", "several.zip");
		test.check("archive compare strips nothing when an archive has several top folders, and says when nothing is"
			" unchanged",
			apart.says("unchanged: nothing\n2 files only in several.zip:\n  app-2/a.txt\n  extra/b.txt\n"
				"2 files only in one.zip:\n  app/a.txt\n") && !apart.says("top folder"), apart.all());
	}

	void kindsOfEntry(testCase& test) {
		writeOneZip();
		test.write("one.tar", oneTar());
		const programAnswer implied = compared(test, "one.zip", "one.tar");
		test.check("archive compare takes a folder a zip only implies, and a mode it does not record, as no difference",
			implied.exit == 2, implied.all());
		test.write("hard.tar", testArchives::tarBlocks({.name = "app/b.txt", .content = "b\n"})
			+ testArchives::tarBlocks({.name = "app/a.txt", .kind = '1', .linkTarget = "app/b.txt"}) + testArchives::tarEnd());
		writeBareZip("copies.zip", {{"app/a.txt", "b\n"}, {"app/b.txt", "b\n"}});
		const programAnswer hard = compared(test, "hard.tar", "copies.zip");
		test.check("archive compare reads a hard link as the file it names", hard.exit == 2 && hard.says("2 files"),
			hard.all());
		test.write("links.tar", testArchives::tarBlocks({.name = "app/a.txt", .kind = '2', .linkTarget = "b.txt"})
			+ testArchives::tarBlocks({.name = "app/b.txt", .content = "b\n"}) + testArchives::tarEnd());
		const programAnswer links = compared(test, "one.tar", "links.tar");
		test.check("archive compare names a file that became a link, apart from the changed files",
			links.says("differ: 1 file whose type changed; unchanged: 1 file, 1 folder\n1 file whose type changed:\n"
				"  app/a.txt  now a link -> b.txt\n"), links.all());
	}

	void checkRefused(testCase& test, const std::string& label, const programAnswer& answer, const std::string& reason) {
		test.check(label, answer.exit == 1 && answer.complains(reason), answer.all());
	}

	void unreadable(testCase& test) {
		writeOneZip();
		checkRefused(test, "archive compare names a second archive that is missing", compared(test, "one.zip", "absent.zip"),
			"no such archive: absent.zip");
		test.write("junk.tar.gz", text::repeat("x", 2048));
		checkRefused(test, "archive compare names a second archive it cannot read", compared(test, "one.zip", "junk.tar.gz"),
			"junk.tar.gz is not a tar archive");
		test.write("cut.tar", text::part(oneTar(), 0, 1024 + 2));
		checkRefused(test, "archive compare names a second archive that ends too soon", compared(test, "one.zip", "cut.tar"),
			"cut.tar ends in the middle of an entry");
		test.write("cut.tar", text::part(oneTar(), 0, 1024 + 512 + 2));
		checkRefused(test, "archive compare reads no cut-off archive as one that holds less",
			compared(test, "one.zip", "cut.tar"), "cut.tar ends in the middle of an entry");
		checkRefused(test, "archive compare asks for the second archive when only one is given",
			test.ft({"archive", "compare", "one.zip"}), "against");
		checkRefused(test, "archive compare refuses a third archive",
			test.ft({"archive", "compare", "one.zip", "one.zip", "one.zip"}), "two archives");
	}

	const testGroup GROUP("unit", {{"archive compare across formats", twoFormats},
		{"archive compare of the same", sameContent}, {"archive compare of top folders", topFolders},
		{"archive compare of kinds of entry", kindsOfEntry}, {"archive compare that is refused", unreadable}});
}
