// What cp, mv and chmod once got wrong about times, modes, access control lists and folders closed to the user.
#include "accessLists.h"
#include "fileTrees.h"
#include "hash.h"
#include "regex.h"

#include <algorithm>
#include <unistd.h>

namespace {
	using namespace fileTrees;

	void copiedAttributes(testCase& test) {
		make(test, "kept", {{"a", "x"}, {"d/f", "x"}});
		const programOptions there = {.folder = "kept"};
		programAnswer::ofShell("touch -d '2026-01-02 03:04:05.678901234' a d/f d && truncate -s 50M holes", there);
		test.ft({"cp", "a", "b"}, there);
		test.ft({"cp", "d", "e"}, there);
		const programAnswer times = programAnswer::of({"stat", "-c", "%y", "b", "e", "e/f"}, there);
		test.same("a copy keeps the whole of a modified time", text::countOf(times.output, "05.678901234"), 3);

		programAnswer::ofShell("printf middle | dd of=holes bs=1M seek=20 conv=notrunc", there);
		test.ft({"cp", "holes", "holesCopied"}, there);
		test.same("a copy of a file with holes holds the same", hash::ofFile("kept/holesCopied", "md5").value_or("no copy"),
			hash::ofFile("kept/holes", "md5").value_or("no file"));
		const auto copied = files::status("kept/holesCopied");
		test.check("and has them too", copied && copied->st_blocks <= 2048);
	}

	// A group of this user besides the one new files get, or that one when there is no other.
	gid_t otherGroup() {
		std::vector<gid_t> groups(static_cast<std::size_t>(std::max(0, ::getgroups(0, nullptr))));
		::getgroups(static_cast<int>(groups.size()), groups.data());
		for(const gid_t group : groups) {
			if(group != ::getegid()) return group;
		}
		return ::getegid();
	}

	void copiedPermissions(testCase& test) {
		const std::string path = make(test, "access", {{"new", "new"}, {"old", "old"}, {"from/f", "new"}, {"to/f", "old"}});
		const programOptions there = {.folder = path};
		files::setMode(path + "/new", 0755);
		files::setMode(path + "/old", 0600);
		files::setMode(path + "/to/f", 0640);
		test.ft({"cp", "new", "fresh"}, there);
		test.same("a copy to a new place has the mode of its source", permissionsOf(path + "/fresh"), "755");
		test.answers("cp --force replaces a file", test.ft({"cp", "--force", "new", "old"}, there), 0, "replaced");
		test.same("with its content, not its mode", Json::list({test.read("access/old"), permissionsOf(path + "/old")}),
			Json::list({"new", "600"}));
		test.ft({"cp", "--force", "--pairs", "from", "to"}, there);
		test.ft({"cp", "--force", "from/f", "to/f"}, there);
		test.same("also in a folder", Json::list({test.read("access/to/f"), permissionsOf(path + "/to/f")}),
			Json::list({"new", "640"}));

		const gid_t group = otherGroup();
		if(group == ::getegid() || ::chown((path + "/old").c_str(), static_cast<uid_t>(-1), group) != 0) return;
		test.ft({"cp", "--force", "new", "old"}, there);
		const auto replaced = files::status(path + "/old");
		test.check("and the group of the file stays", replaced && replaced->st_gid == group);
	}

	// Where the folder's file system keeps access control lists.
	void copiedLists(testCase& test) {
		const std::string path = make(test, "lists", {{"new", "new"}, {"old", "old"}, {"plain", "plain"},
			{"d/f", "x"}, {"shared/", ""}});
		const programOptions there = {.folder = path};
		const std::string list = accessLists::letting(65534, accessLists::WRITE);
		const std::string otherList = accessLists::letting(65533, accessLists::READ);
		const std::string folderList = accessLists::letting(65534, accessLists::ENTER);
		if(!accessLists::give(path + "/new", list)) return;
		accessLists::give(path + "/old", otherList);
		accessLists::give(path + "/d", folderList);
		accessLists::give(path + "/d", folderList, accessLists::DEFAULT_FOR_NEW);
		accessLists::give(path + "/shared", folderList, accessLists::DEFAULT_FOR_NEW);

		test.ft({"cp", "new", "fresh"}, there);
		test.same("a copy to a new place has the access control list of its source", accessLists::of(path + "/fresh"), list);
		test.ft({"cp", "--force", "new", "old"}, there);
		test.same("one that replaces a file has the list of that", accessLists::of(path + "/old"), otherList);
		test.ft({"cp", "--force", "new", "plain"}, there);
		test.same("or none, with its mode", Json::list({accessLists::of(path + "/plain"), permissionsOf(path + "/plain")}),
			Json::list({"", permissionsOf(path + "/d/f")}));
		test.ft({"cp", "d", "e"}, there);
		test.same("a folder is copied with both its lists",
			Json::list({accessLists::of(path + "/e"), accessLists::of(path + "/e", accessLists::DEFAULT_FOR_NEW)}),
			Json::list({folderList, folderList}));
		test.ft({"cp", "plain", "shared"}, there);
		test.check("a file copied into a folder with a default list gets one",
			!accessLists::of(path + "/shared/plain").empty());
	}

	// A folder in the machine's shared memory, gone with this object.
	class sharedMemoryFolder {
	public:
		sharedMemoryFolder() : path("/dev/shm/ft-files-" + std::to_string(::getpid())) { files::makeFolder(path); }
		sharedMemoryFolder(const sharedMemoryFolder&) = delete;
		sharedMemoryFolder& operator=(const sharedMemoryFolder&) = delete;
		~sharedMemoryFolder() { programAnswer::of({"rm", "-rf", path}); }

		const std::string path;
	};

	// Another filesystem than that of the test's folder, where there is one.
	void anotherFilesystem(testCase& test) {
		const std::string path = make(test, "here", {{"d/f", "x"}, {"top", "y"}});
		const auto shared = files::status("/dev/shm");
		if(!files::isWritable("/dev/shm") || !shared || shared->st_dev == files::status(path)->st_dev) return;
		const sharedMemoryFolder memory;
		const std::string& there = memory.path;
		test.setTime("here/d/f", 1700000000);
		files::setMode(path + "/d", 0750);
		test.answers("two files for one place on another filesystem are refused",
			test.ft({"mv", "--pairs", "d", there + "/d", "top", there + "/d/f"}, {.folder = path}), 1, "would both land on");
		test.answers("a move to another filesystem says so", test.ft({"mv", "d", there}, {.folder = path}), 0,
			"went to another filesystem");
		test.same("and keeps content, time and mode",
			Json::list({test.read(there + "/d/f"), files::modified(there + "/d/f"), permissionsOf(there + "/d")}),
			Json::list({"x", 1700000000, "750"}));
		const std::string list = accessLists::letting(65534, accessLists::WRITE);
		test.write(there + "/top", "old");
		if(!accessLists::give(path + "/top", list)) return;
		if(!accessLists::give(there + "/top", accessLists::letting(65533, accessLists::READ))) return;
		test.ft({"mv", "--force", "top", there}, {.folder = path});
		test.same("a file moved there over another keeps its own list",
			Json::list({test.read(there + "/top"), accessLists::of(there + "/top")}), Json::list({"y", list}));
	}

	void closedFolders(testCase& test) {
		if(::getuid() == 0) return;
		const std::string path = make(test, "shut", {{"d/f", "x"}, {"d/locked/g", "y"}});
		files::setMode(path + "/d/locked", 0);
		test.answers("cp of a folder with a closed one in it is refused", test.ft({"cp", "d", "e"}, {.folder = path}), 1,
			"cannot read the folder d/locked/ (mode 0000: not entered, not listed); nothing was changed");
		test.answers("mv renames it", test.ft({"mv", "d", "e"}, {.folder = path}), 0,
			"the count lacks what is in e/locked/ (mode 0000: not entered, not listed)");
		files::setMode(path + "/e/locked", 0755);
		test.same("whole", asJson(contentsOf(path)), asJson({{"e/f", "x"}, {"e/locked/g", "y"}}));
	}

	void openedFolders(testCase& test) {
		if(::getuid() == 0) return;
		const std::string path = make(test, "shut", {{"d/in/f", "x"}, {"d/in/deeper/g", "y"}});
		files::setMode(path + "/d/in/f", 0);
		files::setMode(path + "/d/in/deeper", 0);
		files::setMode(path + "/d/in", 0);
		test.answers("chmod goes into the folders it opens",
			test.ft({"chmod", "--recursive", "u+rwX", "d"}, {.folder = path}), 0,
			"changed 3 of 5 paths under d/; done");
		test.same("and changes what is in them",
			Json::list({permissionsOf(path + "/d/in/f"), permissionsOf(path + "/d/in/deeper")}), Json::list({"600", "700"}));
		files::setMode(path + "/d/in", 0);
		const programAnswer answer = test.ft({"chmod", "--recursive", "go-r", "d"}, {.folder = path});
		test.answers("chmod names a folder that stays closed", answer, 1, "could not read d/in/ (mode 0000");
		test.check("and does not say done", !text::contains(answer.all(), "done"), answer.all());
	}

	// What cannot be read on one side of a comparison is named, and the rest is compared all the same.
	void unreadableSides(testCase& test) {
		if(::getuid() == 0) return;
		const std::string path = make(test, "sides", {{"l/a", "1\n"}, {"r/a", "2\n"}, {"l/b", "1\n"}, {"r/b", "1\n"},
			{"l/shut/c", "c"}, {"r/shut/c", "c"}, {"r/z", "z"}});
		files::setMode(path + "/l/b", 0);
		files::setMode(path + "/l/shut", 0);
		const programAnswer answer = test.ft({"diff", "l", "r"}, {.folder = path});
		test.answers("diff counts what it could not read apart", answer, 1,
			"l/ and r/: 1 differs, 2 could not be read, 1 mode changed, 1 only in right, 0 identical");
		test.check("names it with its side",
			regex::matches(R"(~could not be read \(2\)\n  b +in l/; mode .*\n  shut/ +in l/\n~)", answer.all()), answer.all());
		test.check("and goes on", text::contains(answer.all(), "only in right (1)\n  z\n"), answer.all());
	}

	struct modeChange {
		mode_t before;
		std::string mode;
		std::string after;
	};

	void modesOfFolders(testCase& test) {
		const std::string folder = make(test, "modes", {{"d/", ""}, {"f", "x"}}) + "/d";
		const std::vector<modeChange> changes = {{02775, "755", "2755"}, {06775, "0755", "6755"}, {04775, "2755", "6755"},
			{02775, "00755", "755"}, {02775, "g=rx", "2755"}, {02775, "u=rwX,go=rX", "2755"}, {02775, "g-s", "775"},
			{02775, "u=rwxs", "6775"}};
		for(const modeChange& change : changes) {
			files::setMode(folder, change.before);
			test.ft({"chmod", change.mode, "modes/d"});
			const std::string before = text::format("%o", static_cast<unsigned>(change.before));
			test.same("chmod " + change.mode + " of a folder with mode " + before, permissionsOf(folder), change.after);
			if(change.mode == "00755") continue;
			files::setMode(folder, change.before);
			programAnswer::of({"chmod", change.mode, folder});
			test.same("is what chmod itself does", permissionsOf(folder), change.after);
		}
		files::setMode("modes/f", 06755);
		test.ft({"chmod", "755", "modes/f"});
		test.same("a file loses setuid and setgid", permissionsOf("modes/f"), "755");
	}

	void refusedChanges(testCase& test) {
		if(::getuid() == 0) return;
		make(test, "refused", {{"k/a", "x"}, {"k/b", "x"}});
		const programAnswer answer = test.ft({"chmod", "--recursive", "--force", "600", "refused/k"});
		test.answers("chmod counts the changes that were made", answer, 1, "changed 1 of 3 paths under refused/k/");
		test.answers("and names the others", answer, 1, "could not change refused/k/a (Permission denied), refused/k/b");
		test.answers("chmod of a file that is not mine is refused", test.ft({"chmod", "600", "/etc/hostname"}), 1,
			"cannot change /etc/hostname (Operation not permitted)");
	}

	const testGroup GROUP("files", {{"copied attributes", copiedAttributes}, {"copied permissions", copiedPermissions},
		{"copied access control lists", copiedLists}, {"another filesystem", anotherFilesystem},
		{"closed folders", closedFolders}, {"folders that chmod opens", openedFolders}, {"unreadable sides", unreadableSides},
		{"modes of folders", modesOfFolders}, {"refused changes", refusedChanges}});
}
