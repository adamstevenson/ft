// Compressed files read as their text, and archives of every kind listed, read and extracted.
#include "testArchives.h"

#include "files.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <algorithm>

namespace {
	void compressedLogs(testCase& test) {
		test.write("a.log", "ERROR one\nINFO two\n");
		test.write("a.log.1.gz", testArchives::gzip("ERROR three\nINFO four\n"));
		test.write("x.gz", testArchives::gzip("first\nsecond\n"));
		test.write("old.log.xz", std::string("\xFD" "7zXZ\0\0\x04" "ERROR", 13));
		const programAnswer found = test.ft({"grep", "-r", "ERROR", "."});
		test.check("grep -r matches in a plain log and its gzip-compressed rotation, counting both",
			found.exit == 0 && found.says("a.log:1:ERROR one") && found.says("a.log.1.gz:1:ERROR three")
				&& text::startsWith(found.output, "2 matching lines in 2 of 3 files"), found.all());
		test.check("grep -r names a compressed file it cannot decompress instead of skipping it silently",
			found.says("old.log.xz (does not decompress"), found.output);
	}

	void bareGzip(testCase& test) {
		test.write("x.gz", testArchives::gzip("first\nsecond\n"));
		const programAnswer shown = test.ft({"show", "x.gz"});
		test.check("show of a .gz prints its text and says gzip-compressed in the header", shown.exit == 0
			&& text::contains(shown.verdict(), "gzip-compressed") && shown.says("2:second"), shown.all());
		const programAnswer tallied = test.ft({"tally", "x.gz"});
		test.check("tally counts the lines of a .gz and notes it read them decompressed", tallied.exit == 0
			&& tallied.says("second") && tallied.says("note: x.gz: gzip-compressed"), tallied.all());
		const programAnswer listed = test.ft({"archive", "list", "x.gz"});
		test.check("archive lists a bare .gz as one member named without .gz", listed.exit == 0
			&& listed.says("holds 1 file, 13 bytes unpacked") && regex::matches("~ 13  x$~m", listed.output), listed.all());
		const programAnswer extracted = test.ft({"archive", "--to", "out", "extract", "x.gz"});
		test.check("archive extracts a bare .gz as its one file", extracted.exit == 0
			&& test.read("out/x") == "first\nsecond\n", extracted.all());
	}

	// The folder p with a script and a link to it, packed by tar with these flags.
	void packTar(testCase& test, const std::string& flags, const std::string& archive) {
		test.write("p/run.sh", "#!/bin/sh\necho hi\n", 0755);
		test.makeLink("run.sh", "p/run.link");
		const programAnswer packed = programAnswer::ofShell("tar " + flags + " -cf " + archive + " p");
		if(packed.exit != 0) test.stop("tar cannot make " + archive + ": " + packed.errors);
	}

	// Whether a line of tar -tvf has its row with the same mode, name and link target.
	bool isListed(const std::string& tarLine, const programAnswer& listed) {
		const Strings fields = regex::split("~\\s+~", tarLine, 6);
		return fields.size() == 6 && regex::matches("~^ " + regex::quoted(fields[0]) + " \\d{3}\\s+\\S+  "
			+ regex::quoted(fields[5]) + "$~m", listed.output);
	}

	void tarOfXz(testCase& test) {
		packTar(test, "-J", "t.tar.xz");
		const Strings tarLines = programAnswer::of({"tar", "-tvJf", "t.tar.xz"}).lines();
		const programAnswer listed = test.ft({"archive", "list", "t.tar.xz"});
		test.check("archive lists a .tar.xz with the modes, names and link targets tar -tvJf shows",
			listed.exit == 0 && tarLines.size() == 3
				&& std::all_of(tarLines.begin(), tarLines.end(), [&](const std::string& line) { return isListed(line, listed); })
				&& listed.says("holds 1 file, 1 link, 1 folder"), listed.all() + text::join("\n", tarLines));

		const programAnswer extracted = test.ft({"archive", "--to", "out", "extract", "t.tar.xz"});
		const auto script = files::status("out/p/run.sh");
		test.check("archive extracts a .tar.xz keeping the 0755 mode and the symlink", extracted.exit == 0
			&& script && (script->st_mode & 0777) == 0755 && files::linkTarget("out/p/run.link").value_or("") == "run.sh"
			&& test.read("out/p/run.sh") == "#!/bin/sh\necho hi\n", extracted.all());

		test.write("cut.tar.xz", text::part(test.read("t.tar.xz"), 0, 40));
		const programAnswer cut = test.ft({"archive", "list", "cut.tar.xz"});
		test.check("archive reports a truncated .tar.xz as not decompressing, with the reason", cut.exit == 1
			&& cut.complains("does not decompress: unexpected end of file"), cut.errors);
	}

	void tarsOfBzip2AndZstd(testCase& test) {
		packTar(test, "-j", "t.tbz2");
		const programAnswer bzip2 = test.ft({"archive", "list", "t.tbz2"});
		files::removeFile("p/run.link");
		packTar(test, "--zstd", "t.tar.zst");
		const programAnswer zstd = test.ft({"archive", "list", "t.tar.zst"});
		test.check("archive lists a .tbz2 and a .tar.zst", bzip2.exit == 0 && bzip2.says("p/run.link -> run.sh")
			&& zstd.exit == 0 && zstd.says("p/run.sh"), bzip2.all() + zstd.all());
		const programAnswer without = test.ft({"archive", "list", "t.tar.zst"},
			{.environment = testEnvironment::with({{"PATH", test.newFolder()}})});
		test.check("archive lists a .tar.zst where no zstd program is installed", without.exit == 0
			&& without.says("p/run.sh"), without.all());
	}

	// A list shows modes and packing, and marks what extract refuses.
	void riskyNames(testCase& test) {
		const std::string content(400, 'a');
		const bool isPacked = testArchives::writeZip(test.pathOf("r.zip"), {
			{.name = "/etc/x", .content = content, .mode = S_IFREG | 0666},
			{.name = "p/../../h", .content = content, .mode = S_IFREG | 0666},
			{.name = "p/..notes", .content = content, .mode = S_IFREG | 0750},
			{.name = "p/r..v2", .content = content, .mode = S_IFREG | 0666, .isStored = true},
		});
		if(!isPacked) test.stop("cannot write r.zip");
		const programAnswer listed = test.ft({"archive", "list", "r.zip"});
		test.check("archive list marks with ! the absolute and climbing entries extract refuses, and says so first",
			listed.exit == 0 && regex::matches("~^!.*  /etc/x$~m", listed.output)
				&& regex::matches("~^!.*  p/\\.\\./\\.\\./h$~m", listed.output)
				&& text::contains(listed.verdict(), "extract would refuse 2 entries")
				&& listed.says("note: extract refuses /etc/x (an absolute path), p/../../h (a .. segment)"), listed.all());
		test.check("archive list leaves names that only contain two dots unmarked",
			regex::matches("~^ .*  p/\\.\\.notes$~m", listed.output) && regex::matches("~^ .*  p/r\\.\\.v2$~m", listed.output),
			listed.output);
		test.check("archive list of a zip shows each mode, packed size and compression method",
			regex::matches("~^ -rwxr-x--- 750 +\\S+ deflate +400  p/\\.\\.notes$~m", listed.output)
				&& regex::matches("~^ -\\S+ \\d{3} +400 stored +400  p/r\\.\\.v2$~m", listed.output), listed.output);
		const programAnswer extracted = test.ft({"archive", "--to", "out", "extract", "r.zip"});
		test.check("archive extract refuses exactly the entries list marked", extracted.exit == 1
			&& extracted.complains("refused 2 unsafe entries") && !files::exists("out"), extracted.errors);
	}

	std::string namesUnder(const std::string& folder) {
		Strings names = programAnswer::of({"find", folder}).lines();
		std::sort(names.begin(), names.end());
		return text::join("\n", names);
	}

	Strings nestedCopies() {
		return files::matching(files::temporaryFolder() + "/ft-nested-*");
	}

	void nestedArchive(testCase& test) {
		const std::string source = test.newFolder();
		test.write(source + "/docs/readme.txt", "first line\nsecond line\n");
		programAnswer::of({"tar", "-czf", source + "/inner.tar.gz", "-C", source, "docs"});
		const std::string inner = test.read(source + "/inner.tar.gz");
		if(!testArchives::writeZip(test.pathOf("outer.zip"), {{.name = "pkg/inner.tar.gz", .content = inner}})) {
			test.stop("cannot write outer.zip");
		}
		const std::string namesBefore = namesUnder(".");
		const Strings copiesBefore = nestedCopies();
		const programAnswer read = test.ft({"archive", "--member", "pkg/inner.tar.gz/docs/readme.txt", "read", "outer.zip"});
		test.check("archive read prints a text member of a tar.gz inside a zip, numbered", read.exit == 0
			&& read.says("docs/readme.txt in ") && read.says("outer.zip → pkg/inner.tar.gz: 23 bytes, 2 lines")
			&& read.says("1:first line\n2:second line\n"), read.all());
		test.check("archive read writes nothing beside the archive and leaves no temp copy behind",
			namesUnder(".") == namesBefore && nestedCopies() == copiesBefore, namesUnder("."));
		const programAnswer listed = test.ft({"archive", "--member", "pkg/inner.tar.gz", "list", "outer.zip"});
		test.check("archive list with member lists the archive inside the archive", listed.exit == 0
			&& listed.says("outer.zip → pkg/inner.tar.gz holds 1 file, 1 folder"), listed.all());
		const programAnswer missing = test.ft({"archive", "--member", "pkg/inner.tar.gz/docs/none.txt", "read", "outer.zip"});
		test.check("archive read of a missing member names the archive it looked in", missing.exit == 1
			&& missing.complains("pkg/inner.tar.gz holds no file named docs/none.txt"), missing.errors);
	}

	const testGroup GROUP("defects", {{"compressed logs in a search", compressedLogs}, {"a bare gzip file", bareGzip},
		{"tar with xz", tarOfXz}, {"tars with bzip2 and zstd", tarsOfBzip2AndZstd}, {"risky names in a zip", riskyNames},
		{"an archive in an archive", nestedArchive}});
}
