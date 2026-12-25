// What hash, df and stat once left out or got wrong, and names that hold a line break.
#include "fileTrees.h"
#include "hash.h"
#include "regex.h"

#include <set>
#include <unistd.h>

namespace {
	using namespace fileTrees;

	// h/a and h/c are the same; h/b cannot be read.
	void makeWithClosed(testCase& test) {
		make(test, "h", {{"a", "a\n"}, {"b", "b\n"}, {"c", "a\n"}});
		files::setMode("h/b", 0);
	}

	void unreadableFiles(testCase& test) {
		if(::geteuid() == 0) return;
		makeWithClosed(test);
		const programAnswer listed = test.ft({"hash", "h"});
		test.answers("hash goes on past a file it cannot read", listed, 0,
			"all 2 files are identical");
		test.answers("says so in the verdict", listed, 0, "; 1 file could not be read\n");
		test.answers("and names it with the reason", listed, 0, "note: not hashed: h/b (Permission denied)");
		test.answers("--compare finds the copies among the rest", test.ft({"hash", "--compare", "h"}), 0,
			"1 duplicate group");
		test.answers("a digest is looked for in the rest",
			test.ft({"hash", "--check", hash::ofText("a\n", "sha256"), "h/a", "h/b"}), 0,
			"OK: the sha256 of h/a is the digest given; 1 file could not be read");
		test.answers("that file alone is still refused", test.ft({"hash", "h/b"}), 1,
			"cannot read h/b: Permission denied");
		test.makeLink("b", "h/link");
		test.answers("a link to it is no failure either", test.ft({"hash", "--follow", "h"}), 0,
			"1 file could not be read");
	}

	void pairsOfCopies(testCase& test) {
		make(test, "h", {{"a", "1"}, {"b", "1"}, {"c", "2"}, {"d", "2"}});
		const programAnswer answer = test.ft({"hash", "--compare", "h"});
		test.answers("files that all have a copy are said to", answer, 0,
			"4 files: each has a copy; 2 duplicate groups");
		test.check("and no line speaks of unique ones", !answer.says("unique"), answer.output);
	}

	void manifestLines(testCase& test) {
		const std::string digest = hash::ofText("z\n", "sha256");
		make(test, "m", {{"closed/z", "z\n"}, {"folder/", ""},
			{"sums", digest + "  closed/z\n" + digest + "  folder\n" + digest + "  gone\n"}});
		files::setMode("m/closed", 0);
		const programAnswer answer = test.ft({"hash", "--check", "m/sums"});
		files::setMode("m/closed", 0755);
		if(::geteuid() != 0) {
			test.answers("a file in a closed folder is not called missing", answer, 2,
				"closed/z: FAILED (cannot be read: Permission denied)\n");
		}
		test.answers("nor is a folder", answer, 2, "folder: FAILED (it is a folder)\n");
		test.answers("a file that is gone is", answer, 2, "gone: MISSING\n");
		test.answers("a folder is no manifest", test.ft({"hash", "--check", "m"}), 1,
			"cannot read all of the manifest m: Is a directory");
	}

	// "3 paths on 2 filesystems"
	void disksCountedOnce(testCase& test) {
		std::set<dev_t> devices;
		Strings command = {"df"};
		for(const std::string& line : text::split("\n", files::read("/proc/self/mounts").value_or(""))) {
			const Strings fields = text::split(" ", line);
			if(fields.size() < 2 || !text::startsWith(fields[0], "/dev/")) continue;
			const std::optional<struct stat> status = files::status(fields[1]);
			if(!status || text::contains(fields[1], "\\")) continue;
			command.push_back(fields[1]);
			devices.insert(status->st_dev);
		}
		if(command.size() < 3) return;
		const programAnswer answer = test.ft(command);
		const std::string counted = "~^\\d+ paths on " + std::to_string(devices.size()) + " filesystems?\n~";
		test.check("df counts a disk mounted at several places once", regex::matches(counted, answer.output),
			answer.all());
	}

	void byteOrderMarks(testCase& test) {
		test.write("marked", "\xef\xbb\xbf" "ab\n");
		test.write("broken", "\xef\xbb\xbf" "ab\xff\n");
		test.answers("a text with a byte order mark is UTF-8", test.ft({"stat", "marked"}), 0,
			"UTF-8 with a byte order mark");
		test.answers("unless the bytes after the mark are not", test.ft({"stat", "broken"}), 0,
			"a UTF-8 byte order mark, but bytes after it that are not UTF-8");
	}

	void hardLinksBehindALink(testCase& test) {
		const std::string path = make(test, "twins", {{"x", "1"}});
		if(::link((path + "/x").c_str(), (path + "/y").c_str()) != 0) test.stop("cannot link twins/y");
		test.makeLink("x", "twins/short");
		test.answers("stat of a link names the file it leads to among the hard links, not the link",
			test.ft({"stat", "twins/short"}), 0,
			"names " + path + "/x, " + path + "/y: all 2 names, this one included, sorted");
	}

	void namesWithLineBreaks(testCase& test) {
		const std::string name = "w/a\nFORGED";
		make(test, "w", {{"a\nFORGED", "x"}, {"b\nFORGED", "x"}, {"c\nFORGED/", ""}});
		test.makeLink("gone\nFORGED", "w/d\nFORGED");
		test.write("empty", "");
		test.ft({"archive", "create", "w.tar", "w"});
		test.ft({"archive", "create", "less.tar", "empty"});
		const std::vector<Strings> commands = {{"ls", "w"}, {"ls", "--detail", name}, {"find", "w"}, {"hash", "w"},
			{"hash", "--compare", "w"}, {"hash", "--check", hash::ofText("x", "md5"), "w"},
			{"du", "w"}, {"du", "--by", "disk", "w"},
			{"stat", name, "w/d\nFORGED"}, {"chmod", "--recursive", "g+x", "w"}, {"link", "--broken", "w"},
			{"link", "w/d\nFORGED", name}, {"archive", "list", "w.tar"}, {"archive", "compare", "w.tar", "less.tar"},
			{"archive", "--to", "out", "extract", "w.tar"}, {"mv", "--parents", "--name", "a*", "w", "moved/"},
			{"cp", "w/b\nFORGED", "copy\nFORGED"}, {"rm", "--name", "b*", "w"}, {"rm", "w/none\nFORGED"}};
		for(const Strings& command : commands) {
			const std::string answer = test.ft(command).all();
			test.check(text::join(" ", command) + ": a name stays on its line",
				text::contains(answer, "\\nFORGED") && !text::contains(answer, "\nFORGED"), answer);
		}
		const programAnswer data = test.ft({"--records", "find", "out"});
		test.check("the data of a row keep the name as it is", data.says("out/w/a\\nFORGED\\t1\\n"), data.output);
	}

	const testGroup GROUP("files", {{"files hash cannot read", unreadableFiles}, {"pairs of copies", pairsOfCopies},
		{"lines of a manifest", manifestLines}, {"a disk at several places", disksCountedOnce},
		{"byte order marks", byteOrderMarks}, {"hard links behind a link", hardLinksBehindALink},
		{"names with line breaks", namesWithLineBreaks}});
}
