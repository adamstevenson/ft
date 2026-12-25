// What mkdir, chmod, link, ls, find, stat and mv once got wrong about the folders they are given.
#include "fileTree.h"
#include "fileTrees.h"
#include "regex.h"
#include "testEnvironment.h"

#include <cerrno>
#include <cstdio>
#include <unistd.h>

namespace {
	using namespace fileTrees;

	void flagsOfMkdir(testCase& test) {
		test.answers("mkdir -p makes the folder alone", test.ft({"mkdir", "-p", "a/b"}), 0,
			"created a/b (2 new folders)");
		test.check("and none named -p", files::isFolder("a/b") && !files::exists("-p"));
		test.answers("any other flag is refused", test.ft({"mkdir", "--mode", "700", "e"}), 1,
			"'--mode' looks like a flag, and ft mkdir takes none; write ./--mode for a folder of that name");
		test.check("before a folder is made", !files::exists("e") && !files::exists("700"));
		test.answers("after -- it is a name", test.ft({"mkdir", "--", "-m"}), 0, "created -m");
		test.check("the schema does not show it", !test.ft({"schema", "mkdir"}).says("\"parents\""));
	}

	void countedFolders(testCase& test) {
		test.answers("a folder left and entered again counts once", test.ft({"mkdir", "new/../new/deep"}), 0,
			"(2 new folders)");
		test.write("file", "x\n");
		test.answers("a file met after .. is seen beforehand", test.ft({"mkdir", "fresh/../file/x"}), 1,
			"nothing was created");
		test.check("so nothing is made", !files::exists("fresh"));
		test.makeLink("new", "link");
		test.answers("a linked folder counts what is missing in it", test.ft({"mkdir", "link/deep/er"}), 0,
			"(1 new folder)");
	}

	void deepFolders(testCase& test) {
		const programAnswer answer = test.ft({"mkdir", text::repeat("d/", 1900)});
		test.answers("mkdir makes 1,900 folders, one in the other", answer, 0, "(1900 new folders)");
		test.inTime("without a walk from the top for each", answer, 1.5);
	}

	void umaskOfChmod(testCase& test) {
		make(test, "modes", {{"f", "x"}, {"g", "x"}, {"h", "x"}});
		for(const std::string& name : Strings{"f", "g", "h"}) files::setMode("modes/" + name, 0444);
		::umask(022);
		test.answers("+w without a who leaves out what the umask holds back", test.ft({"chmod", "+w", "modes/f"}), 0,
			"rw-r--r-- 644");
		test.ft({"chmod", "=rx", "modes/g"});
		test.same("= sets what it allows", permissionsOf("modes/g"), "555");
		::umask(077);
		test.ft({"chmod", "+x", "modes/h"});
		test.same("+x is the owner's alone under 077", permissionsOf("modes/h"), "544");
		test.ft({"chmod", "a+x", "modes/h"});
		test.same("a names everyone, whatever the umask", permissionsOf("modes/h"), "555");
	}

	void pathsGivenTwice(testCase& test) {
		make(test, "c", {{"a", "x"}, {"sub/b", "x"}});
		files::setMode("c/a", 0644);
		files::setMode("c/sub/b", 0644);
		test.check("chmod of one path given twice is one change",
			text::startsWith(test.ft({"chmod", "600", "c/a", "./c/a"}).output, "c/a: rw-r--r-- 644 → rw------- 600"));
		test.answers("a folder in one given too is changed once",
			test.ft({"chmod", "--recursive", "u+x", "c", "c/sub"}), 0, "changed 2 of 4 paths");

		test.makeLink("gone", "c/sub/broken");
		test.makeLink("a", "c/whole");
		test.answers("link counts each link once", test.ft({"link", "--broken", "c", "c/sub"}), 0, "(of 2 links)");
		test.answers("however its folder is spelled", test.ft({"link", "--broken", "c", "./c/"}), 0, "(of 2 links)");
	}

	void topFolder(testCase& test) {
		const programAnswer answer = test.ft({"ls", "/"});
		test.check("ls / writes one slash", answer.exit == 0 && answer.says("  /") && !answer.says("  //"),
			answer.output);
	}

	void crowdOfFolders(testCase& test) {
		for(int number = 0; number < 60; number++) test.makeFolder("a/big/" + std::to_string(number));
		const programAnswer folders = test.ft({"find", "--type", "d", "a"});
		test.answers("a crowd of folders is not called files", folders, 0, "a/big/ (60 entries)\n");
		test.answers("nor in the note", folders, 0, "note: a/big/ (60 entries, largest 0 bytes) is one row");
		for(int number = 0; number < 60; number++) test.write("b/big/" + std::to_string(number), "x");
		test.write("b/one", "x");
		test.answers("a crowd of files is", test.ft({"ls", "-r", "b"}), 0, "  60 files     b/big/\n");
	}

	// The commands of git that ft ran for these arguments, each a line of the log a git before the real one keeps.
	std::size_t gitRuns(testCase& test, const Strings& arguments) {
		test.write("bin/git", "#!/bin/sh\necho run >> \"$GIT_RUNS\"\nPATH=\"$REAL_PATH\" exec git \"$@\"\n", 0755);
		test.write("runs", "");
		const std::string path = ::getenv("PATH");
		test.ft(arguments, {.environment = testEnvironment::with({{"PATH", test.pathOf("bin") + ":" + path},
			{"REAL_PATH", path}, {"GIT_RUNS", test.pathOf("runs")}})});
		return static_cast<std::size_t>(text::countOf(test.read("runs"), "run\n"));
	}

	void gitOfManyPaths(testCase& test) {
		make(test, "repository", {{"a", "x"}, {"b", "x"}, {"c", "x"}, {"d", "x"}});
		programAnswer::ofShell("git init -q . && git add a", {.folder = "repository"});
		const Strings paths = {"repository/a", "repository/b", "repository/c", "repository/d"};
		for(const std::string& command : Strings{"ls", "stat"}) {
			Strings several = paths;
			several.insert(several.begin(), command);
			const std::size_t forOne = gitRuns(test, {command, paths[0]});
			test.check(command + " asks git", forOne > 0);
			test.same(command + " asks it no more often for four files of one folder", gitRuns(test, several), forOne);
			const programAnswer answer = test.ft(several);
			test.check("and knows the state of each", answer.says("staged") && answer.says("untracked"), answer.output);
		}
	}

	void hardLinksOfManyPaths(testCase& test) {
		constexpr int FILES = 300;
		Strings command = {"stat"};
		test.makeFolder("names");
		for(int number = 0; number < FILES; number++) {
			const std::string name = std::to_string(number);
			test.write("files/" + name, "x");
			for(int other = 0; other < 10; other++) test.write("others/" + name + "." + std::to_string(other), "");
			if(::link(("files/" + name).c_str(), ("names/" + name).c_str()) != 0) test.stop("cannot link " + name);
			command.push_back("files/" + name);
		}
		const programAnswer answer = test.ft(command);
		test.answers("stat finds the other name of each file", answer, 0,
			"/names/299, files/299: all 2 names, this one included, sorted");
		test.inTime("in one walk for all of them", answer, 1.5);

		test.makeLink("gone", "broken");
		if(::link("broken", "names/broken") != 0) return;
		test.answers("a broken link has other names too", test.ft({"stat", "broken"}), 0,
			"/names/broken, broken: all 2 names");
	}

	// The places something is mounted at, which one disk can be at several times.
	Strings mountedFolders() {
		Strings folders;
		for(const std::string& line : text::split("\n", files::read("/proc/self/mountinfo").value_or(""))) {
			const Strings fields = text::split(" ", line);
			if(fields.size() > 4 && files::isFolder(fields[4])) folders.push_back(fields[4]);
		}
		return folders;
	}

	void movesBetweenMounts(testCase& test) {
		const std::string absent = "/no-such-file-of-the-tests";
		Strings wrong;
		const Strings folders = mountedFolders();
		for(const std::string& from : folders) {
			for(const std::string& to : folders) {
				const bool isMoved = ::rename((from + absent).c_str(), (to + absent).c_str()) == 0;
				if(isMoved) test.stop("a file of no name was moved");
				const bool isRefused = errno == EXDEV;
				if(!isRefused && errno != ENOENT) continue;
				if(fileTree::sameMount(from + "/.", to) == isRefused) wrong.push_back(from + " to " + to);
			}
		}
		test.same("mv knows beforehand where the system refuses a rename", wrong, Strings{});
	}

	const testGroup GROUP("files", {{"flags given to mkdir", flagsOfMkdir}, {"folders mkdir counts", countedFolders},
		{"folders made deep", deepFolders, company::none}, {"the umask in chmod", umaskOfChmod},
		{"paths given twice", pathsGivenTwice}, {"the top folder listed", topFolder},
		{"a crowd of folders", crowdOfFolders}, {"git asked for many paths", gitOfManyPaths},
		{"hard links of many paths", hardLinksOfManyPaths, company::none},
		{"moves between mounts", movesBetweenMounts}});
}
