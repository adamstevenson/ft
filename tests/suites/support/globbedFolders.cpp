// files::matching() on folders: a glob that ends in a slash, and folders that are closed to the user.
#include "files.h"
#include "testCase.h"

#include <sys/stat.h>
#include <unistd.h>

namespace {
	void foldersAlone(testCase& test) {
		test.write("a/file", "");
		test.write("b.txt", "");
		test.makeLink("a", "link");
		test.same("a glob that ends in a slash matches folders alone", files::matching("*/"), Strings({"a", "link"}));
		test.same("one without it matches files too", files::matching("*"), Strings({"a", "b.txt", "link"}));
		test.same("the root keeps its slash", files::matching("/"), Strings{"/"});
	}

	Strings closedTo(const std::string& glob) {
		Strings closed;
		files::matching(glob, closed);
		return closed;
	}

	void closedFolders(testCase& test) {
		// Nothing is closed to root.
		if(::geteuid() == 0) return;
		test.write("closed/in/z.txt", "");
		test.write("open/in/z.txt", "");
		test.makeFolder("listed");
		::chmod("closed", 0);
		::chmod("listed", 0400);
		test.same("one whose files are asked for", closedTo("closed/*"), Strings{"closed"});
		test.same("one that a plain name in it follows", closedTo("*/in/*.txt"), Strings({"closed", "listed"}));
		test.same("one above the folder of the files", closedTo("closed/in/*"), Strings{"closed"});
		test.same("one the glob does not look into is not named", closedTo("*"), Strings{});
		test.same("nor is an open one without a match", closedTo("open/*.md"), Strings{});
		test.same("nor a folder that is not there", closedTo("none/*"), Strings{});
		Strings closed;
		test.same("what matches elsewhere is found", files::matching("*/in/*.txt", closed), Strings{"open/in/z.txt"});
		files::matching("closed/*", closed);
		test.same("and a folder met again is named once", closed, Strings({"closed", "listed"}));
		::chmod("closed", 0700);
		::chmod("listed", 0700);
	}

	const testGroup GROUP("support", {{"globs for folders", foldersAlone}, {"closed folders in a glob", closedFolders}});
}
