// What a file keeps when ft writes it: its mode, group, access control list, links and line endings.
#include "accessLists.h"
#include "editChecks.h"
#include "files.h"

#include <algorithm>
#include <unistd.h>

using namespace editChecks;

namespace {
	void modeAndHardLinks(testCase& test) {
		test.write("program.sh", "one\n");
		makeHardLink(test, "program.sh", "otherName.sh");
		files::setMode("program.sh", 06755);
		test.answers("an edit says that a hard link keeps the old content",
			test.ft({"replace", "one", "two", "program.sh"}), 0, "hard link");
		test.same("and keeps setuid and setgid", modeOf(test, "program.sh"), "6755");
	}

	// The groups this user has beside the one its files get.
	std::vector<gid_t> otherGroups() {
		std::vector<gid_t> groups(static_cast<std::size_t>(std::max(0, ::getgroups(0, nullptr))));
		::getgroups(static_cast<int>(groups.size()), groups.data());
		std::erase(groups, ::getegid());
		return groups;
	}

	long long groupOf(const std::string& path) {
		const std::optional<struct stat> status = files::status(path);
		if(!status) return -1;
		return status->st_gid;
	}

	void group(testCase& test) {
		const std::vector<gid_t> groups = otherGroups();
		if(groups.empty()) return;
		const long long given = groups[0];
		test.write("shared.txt", "one\n");
		if(::chown("shared.txt", static_cast<uid_t>(-1), groups[0]) != 0) test.stop("cannot give shared.txt its group");
		test.ft({"replace", "one", "two", "shared.txt"});
		test.same("replace keeps the group of the file", groupOf("shared.txt"), given);
		test.ft({"rereplace", "t.o", "one", "shared.txt"});
		test.same("rereplace keeps the group of the file", groupOf("shared.txt"), given);
		test.ft({"write", "--force", "shared.txt"}, {.input = "three\n"});
		test.same("so does write", groupOf("shared.txt"), given);
		// In place, as a file written anew by the test would lose the group.
		programAnswer::ofShell("printf 'three\\r\\n' > shared.txt");
		test.ft({"encoding", "--to-lf", "shared.txt"});
		test.same("and encoding", groupOf("shared.txt"), given);
	}

	// Where the folder's file system keeps lists.
	void accessControlList(testCase& test) {
		test.write("listed.txt", "one\r\n");
		const std::string file = test.pathOf("listed.txt");
		const std::string list = accessLists::letting(65534, accessLists::READ);
		if(!accessLists::give(file, list)) return;
		const std::string id = saved(test, {"listed.txt"});
		test.ft({"archive", "create", "listed.tar", "listed.txt"});
		const std::vector<std::pair<std::string, Strings>> changes = {
			{"an edit", Strings{"replace", "one", "two", "listed.txt"}},
			{"a conversion", Strings{"encoding", "--to-lf", "listed.txt"}},
			{"a restored snapshot", Strings{"snapshot", "--id", id, "restore"}},
			{"an extracted file", Strings{"archive", "--force", "--to", ".", "extract", "listed.tar"}}};
		for(const auto& [change, arguments] : changes) {
			test.same(change + " is made to a file with an access control list", test.ft(arguments).exit, 0);
			test.check("and keeps the list", accessLists::of(file) == list);
		}
	}

	void conversions(testCase& test) {
		test.write("converted/target.txt", "one\r\n");
		test.makeLink("target.txt", "converted/alias.txt");
		makeHardLink(test, "converted/target.txt", "converted/otherName.txt");
		test.answers("a conversion says that a hard link keeps the old content",
			test.ft({"encoding", "--to-lf", "converted/alias.txt"}), 0, "hard link");
		test.same("and converts the file a link leads to", test.read("converted/target.txt"), "one\n");
		test.check("and leaves the link", files::isLink("converted/alias.txt"));
		if(::getuid() == 0) return;

		test.write("converted/first.txt", "one\r\n");
		test.write("converted/readOnly.txt", "one\r\n", 0444);
		test.answers("a read-only file is not converted",
			test.ft({"encoding", "--to-lf", "converted/first.txt", "converted/readOnly.txt"}), 1, "read-only");
		test.same("nor is one given with it", test.read("converted/first.txt"), "one\r\n");
	}

	void rewrites(testCase& test) {
		startedProgram late = waitingForMore({"write", "raced.txt"}, "late");
		test.write("raced.txt", "theirs");
		late.closeInput();
		late.ending();
		test.same("write leaves a file that was made while its content arrived", test.read("raced.txt"), "theirs");

		test.write("endings.txt", "a\r\nb\nc\nd\n");
		test.ft({"write", "--force", "endings.txt"}, {.input = "x\ny\n"});
		test.same("one CRLF among LF lines does not make a rewrite CRLF", test.read("endings.txt"), "x\ny\n");
		test.write("endings.txt", "a\r\nb\r\n");
		test.answers("a rewrite that keeps CRLF says so",
			test.ft({"write", "--force", "endings.txt"}, {.input = "x\ny\n"}), 0, "CRLF");
		test.same("and does", test.read("endings.txt"), "x\r\ny\r\n");
		test.ft({"write", "--force", "endings.txt"}, {.input = "x\r\ny\nz\r\n"});
		test.same("content with CRLF of its own is written as it is", test.read("endings.txt"), "x\r\ny\nz\r\n");
	}

	void filledFile(testCase& test) {
		test.write("empty.txt", "");
		const programAnswer filled = test.ft({"write", "empty.txt"}, {.input = "\none\n"});
		test.check("an empty file had no blank line to keep", filled.exit == 0 && filled.says("filled the empty file")
			&& !filled.says("already in the file"), filled.all());
	}

	// How its lines end is not known, so it could lose that without a word.
	void unreadableFile(testCase& test) {
		if(::getuid() == 0) return;
		test.write("writeOnly.txt", "a\r\nb\r\n", 0200);
		test.answers("a file that cannot be read is not written again",
			test.ft({"write", "--force", "writeOnly.txt"}, {.input = "a\nc\n"}), 1,
			"cannot read: writeOnly.txt: Permission denied");
		files::setMode("writeOnly.txt", 0600);
		test.same("and keeps its lines", test.read("writeOnly.txt"), "a\r\nb\r\n");
	}

	void newFiles(testCase& test) {
		const std::vector<std::pair<mode_t, std::string>> masks = {{0002, "664"}, {0077, "600"}};
		for(const auto& [mask, mode] : masks) {
			const std::string shown = text::format("%04o", mask);
			::umask(mask);
			test.ft({"write", "masked" + shown + ".txt"}, {.input = "x\n"});
			test.same("a new file has the mode a umask of " + shown + " leaves", modeOf(test, "masked" + shown + ".txt"), mode);
		}
		::umask(022);

		test.answers("content that does not parse is refused",
			test.ft({"write", "--parents", "made/deep/broken.json"}, {.input = "{"}), 1, "nothing was written");
		test.check("without leaving the folders made for it", !files::exists("made"));
		test.answers("that parses it makes them", test.ft({"write", "--parents", "made/deep/sound.json"}, {.input = "{}"}), 0,
			"created");
		test.answers("a file without a name is refused", test.ft({"write", ""}, {.input = "a\n"}), 1,
			"the file name is empty");
	}

	const testGroup GROUP("edit", {{"the mode and hard links of an edited file", modeAndHardLinks},
		{"the group of an edited file", group}, {"the access control list of an edited file", accessControlList},
		{"conversions", conversions}, {"files written again", rewrites}, {"an empty file filled", filledFile},
		{"a file that cannot be read", unreadableFile}, {"files written anew", newFiles}});
}
