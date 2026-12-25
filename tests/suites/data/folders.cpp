// Answers of find, ls, du, df, stat, rm by a rule and ps about files that were once wrong.
#include "encoding.h"
#include "files.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"

#include <fcntl.h>
#include <unistd.h>

namespace {
	void numberedFiles(testCase& test) {
		for(int number = 0; number < 8000; number++) {
			test.write("numbered/out." + std::to_string(number), "");
			test.write("numbered/err." + std::to_string(number), "");
		}
		for(const std::string name : {"out.7.gz", "totals-2026-03-14.csv", "a-2026-03-14.log", "b-2026-03-15.log"}) {
			test.write("numbered/" + name, "");
		}
		const programAnswer listed = test.ft({"find", "--limit", "1", "--exclude", "*.csv", "numbered"});
		test.inTime("numbered files are listed quickly", listed, 2);
		test.answers("an ending held elsewhere is found among many", listed, 0,
			"note: 2 names end in .7 and 1 holds .7 elsewhere (out.7.gz): name=");
	}

	void datedNames(testCase& test) {
		for(const std::string name : {"2026-04-01-x.csv", "2026-04-02.csv", "2026-04-03.csv", "v2026-04.txt",
			"12026-04-01.txt", "2026-04-01.log"}) {
			test.write("dated/" + name, "");
		}
		test.answers("digits held elsewhere", test.ft({"find", "dated"}), 0,
			"note: 2 names end in 0000-00-00.csv (0 for any digit) and 1 holds its digits elsewhere (2026-04-01-x.csv): name=");
	}

	void usedSpace(testCase& test) {
		const auto percent = regex::first(R"(~\n\S+\s+\d+\s+\d+\s+\d+\s+(\d+%)~)",
			programAnswer::of({"df", "-kP", "/"}).output);
		if(percent) test.answers("df counts used as df(1) does", test.ft({"df", "/"}), 0, ", " + (*percent)[1] + " used");
		test.write("old/epoch.txt", "four");
		test.setTime("old/epoch.txt", 0);
		test.answers("a file dated 1970 takes space", test.ft({"du", "old"}), 0, "4 bytes in 1 file");
		test.write("small/a", "b");
		test.write("small/z", "aaaa");
		const programAnswer small = test.ft({"du", "small"});
		test.check("no other entry comes first where the disk holds as much of each",
			!text::contains(small.all(), "comes first"), small.all());
		test.write("picked/a.txt", "three");
		test.write("picked/b.log", "log");
		test.answers("du counts a file given by name only when the filter picks it",
			test.ft({"du", "--name", "*.log", "picked/a.txt", "picked/b.log"}), 0, "3 bytes in 1 file");
		test.answers("and none when it picks none", test.ft({"du", "--name", "*.log", "picked/a.txt"}), 2,
			"no file matching name *.log under picked/a.txt");
		test.answers("in a folder too", test.ft({"du", "--name", "*.zip", "picked"}), 2,
			"no file matching name *.zip under picked");
	}

	void overlappingPaths(testCase& test) {
		test.write("space/a/one", std::string(1000, 'x'));
		test.write("space/a/b/two", std::string(3000, 'y'));
		const programAnswer overlapping = test.ft({"du", "space/a", "space/a/b"});
		test.answers("overlapping paths are totalled once", overlapping, 0, "4000 bytes in 2 files");
		test.answers("each overlapping path has all it holds", overlapping, 0, "     3000   75%  1 file       ");
		test.answers("overlapping paths are said", overlapping, 0,
			"note: the paths overlap: each row counts all under its path, the total every file once");
		test.answers("du expands a glob", test.ft({"du", "space/a/b/t*"}), 0, "3000 bytes in 1 file");
		test.answers("find does too", test.ft({"find", "--type", "f", "space/a/b*"}), 0, "1 file, 3000 bytes");
	}

	void kindsOfText(testCase& test) {
		test.write("empty", "");
		test.answers("an empty file is no binary", test.ft({"stat", "empty"}), 0, "a file of 0 bytes, 0 lines");
		test.write("wide.txt", std::string("\xFF\xFE\0\0a\0\0\0", 8));
		test.answers("stat knows UTF-32", test.ft({"stat", "wide.txt"}), 0, "; UTF-32 little-endian");
		test.write("listed/export.csv",
			"\xFF\xFE" + encoding::converted("one\ntwo\nthree", "UTF-16LE", "UTF-8").value_or(""));
		test.write("listed/program", std::string("\0\n\0\n", 4));
		test.answers("ls counts the lines of UTF-16 text and of no program", test.ft({"ls", "--lines", "listed"}), 0,
			", 3 lines");
	}

	void folderSpelledTwice(testCase& test) {
		test.write("spelled/one.tmp", "1");
		test.write("spelled/below/two.tmp", "22");
		test.answers("find counts a file once under two spellings of its folder",
			test.ft({"find", "--type", "f", "spelled", "./spelled", "spelled/below"}), 0, "2 files, 3 bytes");
		test.write("small/z", "aaaa");
		test.makeLink("../small/z", "spelled/away");
		test.answers("and a link in it once", test.ft({"find", "--type", "l", "spelled", "./spelled/away"}), 0,
			"0 regular files, 1 symlink");
		files::removeFile("spelled/away");
		test.answers("a rule selects in a folder given beside the one it is in",
			test.ft({"rm", "--name", "two.tmp", "spelled", "./spelled/below"}), 0, "deleted 1 file selected");
		test.write("spelled/below/two.tmp", "22");
		test.answers("a rule deletes a file once",
			test.ft({"rm", "--recursive", "--name", "*.tmp", "spelled", "./spelled", "spelled/below"}), 0,
			"deleted 2 files selected");
	}

	void folderBehindLink(testCase& test) {
		test.write("release/a.tmp", "1");
		test.write("release/a.txt", "1");
		test.makeLink("release", "current");
		test.answers("a rule selects in the folder a link leads to", test.ft({"rm", "--name", "*", "current"}), 0,
			"deleted 2 files selected in current");
		const auto left = files::names("release");
		test.check("and leaves the link", files::isLink("current") && left && left->empty());
	}

	class openFile {
	public:
		openFile(const std::string& path, int flags) : own(::open(path.c_str(), flags | O_CLOEXEC)) {}
		openFile(const openFile&) = delete;
		openFile& operator=(const openFile&) = delete;
		~openFile() { ::close(own); }

		int descriptor() const { return own; }

	private:
		int own;
	};

	void deletedFilesStillOpen(testCase& test) {
		test.write("kept/linked", std::string(50000, 'x'));
		::link("kept/linked", "kept/other");
		test.write("kept/sparse", "");
		const openFile linked("kept/linked", O_RDONLY);
		const openFile sparse("kept/sparse", O_RDWR);
		if(::ftruncate(sparse.descriptor(), 3000000000) != 0) test.stop("cannot make a sparse file");
		const startedProgram holder({"sleep", "60"}, {.descriptors = {{3, linked.descriptor()}, {4, sparse.descriptor()}}});
		files::removeFile("kept/linked");
		test.answers("a file with another name left is not deleted", test.ft({"ps", "--deleted", "kept"}), 2,
			"no deleted file");
		files::removeFile("kept/sparse");
		test.answers("a sparse one keeps what the disk holds of it", test.ft({"ps", "--deleted", "kept"}), 0,
			"1 deleted file is still held open, keeping 0B on disk");
	}

	void holdersOfFolder(testCase& test) {
		test.makeFolder("home");
		const startedProgram sleeper = startedProgram::sleeper({}, {.folder = "home"});
		test.answers("a working folder is not written", test.ft({"ps", "--holding", "home"}), 0, ", none writing");
	}

	const testGroup GROUP("data", {{"numbered files", numberedFiles}, {"dated names", datedNames},
		{"used space", usedSpace}, {"overlapping paths", overlappingPaths}, {"kinds of text", kindsOfText},
		{"a folder spelled twice", folderSpelledTwice}, {"a folder behind a link", folderBehindLink},
		{"deleted files still open", deletedFilesStillOpen}, {"holders of a folder", holdersOfFolder}});
}
