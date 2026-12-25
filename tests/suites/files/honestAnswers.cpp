// Answers that say what is there: files in closed folders, folders reached by a link, trees too deep to count, and the
// help of commands whose rows depend on an option.
#include "files.h"
#include "fileTree.h"
#include "regex.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	constexpr int DEEPER_THAN_A_PATH = 2200;

	void closedFolders(testCase& test) {
		if(::geteuid() == 0) return;
		test.write("closed/f", "x\n");
		test.write("open", "x\n");
		files::setMode("closed", 0);
		const std::string reason = "cannot look at closed/f: Permission denied";
		const std::vector<Strings> calls = {{"rm", "closed/f"}, {"mv", "closed/f", "x"}, {"cp", "closed/f", "x"},
			{"chmod", "644", "closed/f"}, {"link", "closed/f"}, {"stat", "closed/f"}, {"du", "closed/f"},
			{"archive", "create", "a.tar", "closed/f"}, {"snapshot", "save", "closed/f"}, {"secrets", "closed/f"},
			{"find", "--samefile", "closed/f", "."}, {"show", "--hex", "closed/f"}, {"df", "closed/f"}};
		for(const Strings& call : calls) {
			const programAnswer refused = test.ft(call);
			test.check("ft " + call[0] + " does not say that a file in a closed folder is missing", refused.exit == 1
				&& refused.complains(reason) && !refused.complains("no such"), refused.all());
		}
		for(const std::string& command : Strings{"show", "tail"}) {
			test.answers(command + " gives the reason too", test.ft({command, "closed/f"}), 1,
				"cannot read: closed/f: Permission denied");
		}
		const programAnswer unread = test.ft({"archive", "list", "closed/a.tar"});
		test.check("archive list does not say so of an archive", unread.exit == 1
			&& unread.complains("cannot look at closed/a.tar: Permission denied"), unread.all());
		const programAnswer listed = test.ft({"ls", "open", "closed/f"});
		test.check("ls names it with the reason", listed.says("NOT listed: " + reason), listed.all());
		const programAnswer described = test.ft({"stat", "open", "closed/f"});
		test.check("stat names it with the reason", described.says("MISSING  " + reason), described.all());
		const programAnswer several = test.ft({"rm", "gone", "closed/f", "gone2", "open"});
		test.check("rm gives each reason once with its paths", several.exit == 1
			&& several.complains("no such file: gone, gone2; " + reason + "; nothing was deleted")
			&& files::isFile("open"), several.all());
		files::setMode("closed", 0700);
	}

	void globsOfFolders(testCase& test) {
		test.write("open/in/a.txt", "x\n");
		test.write("open/file", "x\n");
		for(const std::string& command : Strings{"ls", "stat", "du"}) {
			const programAnswer folders = test.ft({command, "open/*/"});
			test.check(command + " takes a glob that ends in / for folders alone", folders.exit == 0
				&& !folders.says("file:") && !folders.says("open/file"), folders.all());
			const programAnswer none = test.ft({command, "open/f*/"});
			test.check(command + " says when no folder matches one", none.complains("no folder matches open/f*/"), none.all());
		}
		if(::geteuid() == 0) return;
		test.write("closed/b.txt", "x\n");
		files::setMode("closed", 0);
		const programAnswer partly = test.ft({"grep", "x", "*/*.txt", "open/in/*.txt"});
		test.check("a glob names the folder it could not look into", partly.says("could not read closed/"), partly.all());
		const programAnswer deep = test.ft({"ls", "**/*.txt"});
		test.same("and one with ** names it once", text::countOf(deep.all(), "closed/"), 1);
		files::setMode("closed", 0700);
	}

	mode_t modeOf(const std::string& path) {
		const std::optional<struct stat> status = files::status(path);
		if(!status) return 0;
		return status->st_mode & 07777;
	}

	void modesThroughLinks(testCase& test) {
		test.write("real/a", "x\n", 0644);
		test.write("real/sub/b", "x\n", 0644);
		test.write("outside", "x\n", 0644);
		test.makeLink("real", "link");
		test.makeLink("../outside", "real/out");
		const programAnswer changed = test.ft({"chmod", "-R", "go-rwx", "link"});
		test.check("chmod -R on a link to a folder changes what the folder holds", changed.exit == 0
			&& modeOf("real/a") == 0600 && modeOf("real/sub/b") == 0600 && modeOf("real") == 0700, changed.all());
		test.check("chmod -R leaves a link inside alone", modeOf("outside") == 0644, changed.all());
		const programAnswer both = test.ft({"chmod", "-R", "go+rX", "link", "real"});
		test.check("chmod counts what a link and its folder both lead to once", both.exit == 0
			&& both.says("changed 4 of 4 paths"), both.all());
	}

	// A path to the innermost folder would be longer than the system takes.
	void deepTree(testCase& test) {
		test.makeFolder("deep");
		if(::chdir("deep") != 0) test.stop("cannot enter deep");
		for(int depth = 0; depth < DEEPER_THAN_A_PATH; depth++) {
			if(!files::makeFolder("d") || ::chdir("d") != 0) test.stop("cannot go deeper");
		}
		files::write("f1", "one\n");
		files::write("f2", "two\n");
		if(::chdir(test.folder().c_str()) != 0) test.stop("cannot come back");
		const programAnswer packed = test.ft({"archive", "create", "deep.tar", "deep"});
		test.check("archive create says that it could not count all that a deep tree holds", packed.exit == 0
			&& packed.says(": 0 files, ") && packed.says("note: the counts leave out")
			&& packed.says("File name too long"), packed.all());
		const programAnswer listed = test.ft({"archive", "list", "deep.tar"});
		test.check("and the archive holds it", listed.says("holds 2 files, 2201 folders"), listed.verdict());
		const programAnswer zipped = test.ft({"archive", "create", "deep.zip", "deep"});
		test.check("archive create refuses such a tree for a zip", zipped.exit == 1
			&& zipped.complains("File name too long") && !files::exists("deep.zip"), zipped.errors);
		programAnswer::of({"rm", "-rf", test.pathOf("deep")});
	}

	void helpOfRows(testCase& test) {
		const programAnswer stat = test.ft({"help", "stat"});
		test.check("the help of stat names --detail, which prints all it describes",
			stat.says("ft stat [--detail] <path...>") && regex::matches("~^ +--detail~m", stat.output), stat.output);
		const programAnswer ls = test.ft({"help", "ls"});
		test.check("the help of ls gives the line count to --lines", ls.says("[--lines]")
			&& !ls.says("modified time, line count and path"), ls.output);
	}

	const testGroup GROUP("files", {
		{"files in closed folders", closedFolders}, {"globs of folders", globsOfFolders},
		{"modes through links", modesThroughLinks},
		{"a tree deeper than a path", deepTree},
		{"help of rows", helpOfRows},
	});
}
