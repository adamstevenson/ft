// ft ls, and the paths every command prints under --relative-to, which ft-mcp passes with a base.
#include "answerWords.h"
#include "files.h"
#include "regex.h"
#include "testCase.h"
#include "wallClock.h"

#include <unistd.h>

namespace {
	using namespace answerWords;

	void writeListed(testCase& test) {
		test.write("lsdir/a.php", "<?php\n$a = 1;\n");
		test.write("lsdir/b.txt", "one\ntwo\nthree\n");
		test.write("lsdir/sub/c.php", "<?php\n");
		test.setTime("lsdir/b.txt", wallClock::epochOf(2020, 1, 1, 0, 0, 0));
	}

	void listing(testCase& test) {
		writeListed(test);
		const programAnswer plain = test.ft({"ls", "lsdir"});
		test.check("ls lists a directory with each file size and no line count",
			regex::matches(R"(~\b14\b.*/a\.php$~m)", plain.output) && !plain.says("line"), plain.all());
		test.check("ls marks a directory with a slash and does not descend without -r",
			regex::matches(R"(~^\s+-  \S+ \S+  \S+/sub/$~m)", plain.output) && !plain.says("c.php"), plain.all());
		test.check("ls starts with totals, like wc", text::startsWith(plain.output, "2 files, 1 dir, 28 bytes;"),
			plain.all());
		test.check("ls totals name the newest file, whatever order the rows are in",
			regex::matches(R"(~; newest lsdir/a\.php \(\d{4}-\d\d-\d\d \d\d:\d\d\)$~m)", plain.output), plain.all());

		const programAnswer counted = test.ft({"ls", "--lines", "lsdir"});
		test.check("ls --lines counts each file's lines and totals them",
			regex::matches(R"(~\b14\b.*\b2 lines\b.*/a\.php$~m)", counted.output)
			&& regex::matches(R"(~\b3 lines\b.*/b\.txt$~m)", counted.output)
			&& text::startsWith(counted.output, "2 files, 1 dir, 28 bytes, 5 lines"), counted.all());
		test.check("ls --lines puts a dash in the lines column of a folder, so the paths align",
			regex::matches(R"(~^\s+-  \S+ \S+  - {12}\S+/sub/$~m)", counted.output), counted.all());
	}

	void choosing(testCase& test) {
		writeListed(test);
		const programAnswer named = test.ft({"ls", "-r", "--include", "*.php", "lsdir"});
		test.check("ls -r --include finds files by name, like find -name", hasAll(named.output, {"/a.php", "/sub/c.php"})
			&& !named.says("b.txt"), named.all());
		const programAnswer newer = test.ft({"ls", "--newer", "2021-01-01", "lsdir"});
		test.check("ls --newer keeps only entries modified after it", newer.says("/a.php") && !newer.says("b.txt"),
			newer.all());
		const programAnswer sorted = test.ft({"ls", "--sort", "time", "lsdir"});
		test.check("ls --sort time lists the newest first", sorted.output.find("/a.php") < sorted.output.find("/b.txt"),
			sorted.all());
		const programAnswer glob = test.ft({"ls", "lsdir/*.txt"});
		test.check("ls expands a glob", glob.says("/b.txt") && !glob.says("a.php"), glob.all());
		test.check("ls totals of a single file name no newest", !glob.says("newest"), glob.all());
	}

	// Outside of the folder named, and in the files of a record, a path stays absolute.
	void relativePaths(testCase& test) {
		writeListed(test);
		test.write("lit.txt", "call foo(x).bar\n");
		test.write("gv.txt", "keep one\ndrop two\nkeep three\n");
		const std::string folder = test.folder();
		const std::string literal = test.pathOf("lit.txt");
		const std::string other = test.pathOf("gv.txt");
		const std::string listed = test.pathOf("lsdir");
		const programOptions elsewhere = {.folder = "/"};

		const programAnswer rows = test.ft({"--relative-to", folder, "ls", listed}, elsewhere);
		test.check("--relative-to prints ls rows and the newest file relative to it",
			regex::matches(R"(~  lsdir/b\.txt$~m)", rows.output) && rows.says("; newest lsdir/a.php (")
			&& !rows.says(folder), rows.all());
		const programAnswer found = test.ft({"--relative-to", folder, "grep", "foo", literal, other}, elsewhere);
		test.check("--relative-to prints grep rows relative to it",
			text::startsWith(found.rows(), "lit.txt:1:call foo(x).bar\n"), found.all());
		const programAnswer recorded = test.ft({"--records", "--relative-to", folder, "grep", "foo", literal, other},
			elsewhere);
		const Json record = recorded.json();
		const std::string output = record["output"].text();
		test.check("--relative-to leaves the files a record names absolute", record["files"] == Json(Strings{literal})
			&& regex::matches("~^[^\\n]*\\nlit\\.txt:1:~", output), recorded.all());
		const programAnswer shown = test.ft({"--relative-to", folder, "show", literal}, elsewhere);
		test.check("--relative-to prints the show header relative to it", text::startsWith(shown.output, "lit.txt: lines 1-"),
			shown.all());
		const programAnswer outside = test.ft({"--relative-to", listed, "grep", "foo", literal, other}, elsewhere);
		test.check("--relative-to leaves a path outside it absolute", text::startsWith(outside.rows(), literal + ":1:"),
			outside.all());
		const programAnswer twice = test.ft({"--relative-to", listed, "ls", listed + "/a.php", listed}, elsewhere);
		test.check("--relative-to prints a file directly under it by its name alone, once though named twice",
			regex::count(R"(~  a\.php$~m)", twice.output) == 1, twice.all());
	}

	void missingPaths(testCase& test) {
		writeListed(test);
		const programAnswer missing = test.ft({"ls", "lsdir/missing"});
		test.check("ls of a missing path is an error that names it", missing.exit == 1 && missing.complains("missing"),
			missing.all());
		const programAnswer some = test.ft({"ls", "lsdir/missing", "lsdir/a.php", "lsdir/*.none"});
		test.check("ls lists the paths it can and names the others on its first line", some.exit == 0
			&& text::contains(some.verdict(),
				"; NOT listed: no such file or directory: lsdir/missing; no file matches lsdir/*.none")
			&& some.says("  lsdir/a.php"), some.all());
	}

	void lockedFolder(testCase& test) {
		if(::getuid() == 0) return;
		test.write("lsdir/a.php", "<?php\n");
		test.makeFolder("lslocked", 0300);
		const programAnswer beside = test.ft({"ls", "lslocked", "lsdir/a.php"});
		test.check("ls lists the rest beside a folder that cannot be read", beside.exit == 0
			&& hasAll(beside.output, {"NOT listed: cannot read directory: lslocked/ (mode 0300", "  lsdir/a.php"}),
			beside.all());
		const programAnswer alone = test.ft({"ls", "lslocked"});
		test.check("ls of nothing but a folder that cannot be read is an error",
			alone.exit == 1 && alone.complains("lslocked"), alone.all());
	}

	// A folder of many small files, such as thumbnails, would fill a recursive listing: it is one row, unless it is the
	// folder that was named.
	void crowdedFolder(testCase& test) {
		for(int index = 0; index < 60; index++) {
			test.write(text::format("crowded/thumbs/t-%02d.jpg", index), text::repeat("x", 10));
		}
		test.write("crowded/readme.txt", "one\n");
		test.write("crowded/main.php", "<?php\n");
		const programAnswer whole = test.ft({"ls", "-r", "crowded"});
		test.check("ls -r shows a folder of more than 50 files as one row: count, bytes, newest time", whole.exit == 0
			&& regex::matches(R"(~^\s+600\s+\S+ \S+\s+60 files\s+crowded/thumbs/$~m)", whole.output) && !whole.says("t-01.jpg")
			&& whole.says("crowded/readme.txt"), whole.all());
		test.check("ls -r still totals every file and notes how to list the collapsed folder",
			text::startsWith(whole.output, "62 files, 1 dir, 610 bytes") && regex::matches(
			R"(~^note: crowded/thumbs/ \(60 files, largest 10 bytes\) is one row; paths=\["crowded/thumbs"\] lists it$~m)",
			whole.output), whole.all());
		const programAnswer recorded = test.ft({"--records", "ls", "-r", "crowded"});
		const std::string data = recorded.json()["data"].text();
		test.check("ls -r --records hands on the collapsed folder as path, bytes, newest time",
			regex::matches(R"(~^crowded/thumbs/\t600\t\d{4}-\d\d-\d\dT~m)", data)
			&& !text::contains(data, "t-01.jpg"), recorded.all());
		const programAnswer named = test.ft({"ls", "-r", "crowded/thumbs"});
		test.check("ls -r of the crowded folder itself lists every file", regex::count(R"(~\.jpg$~m)", named.output) == 60,
			named.all());
		const programAnswer pictures = test.ft({"ls", "-r", "--include", "*.jpg", "crowded"});
		test.check("ls -r does not collapse a folder that holds every entry listed",
			regex::count(R"(~\.jpg$~m)", pictures.output) == 60 && !pictures.says("note:"), pictures.all());
	}

	const testGroup GROUP("unit", {{"ls", listing}, {"ls of chosen entries", choosing},
		{"paths relative to a base", relativePaths}, {"ls of missing paths", missingPaths},
		{"ls of a locked folder", lockedFolder}, {"ls of a crowded folder", crowdedFolder}});
}
