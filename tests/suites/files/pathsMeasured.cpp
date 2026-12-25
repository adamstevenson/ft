// ft du of several paths: each has its row, and only paths that share something are said to overlap.
#include "files.h"
#include "startedProgram.h"
#include "testCase.h"

#include <fcntl.h>
#include <unistd.h>

namespace {
	const std::string OVERLAP = "the paths overlap";

	void everyPathAnswered(testCase& test) {
		test.write("a/f1", "hello\n");
		test.makeFolder("b");
		test.makeFolder("emptyd");
		if(::link("a/f1", "b/f1h") != 0) test.stop("cannot link b/f1h");
		const programAnswer linked = test.ft({"du", "a/f1", "b"});
		test.answers("a folder whose files were counted already has a row", linked, 0, "   0%  0 files      b/");
		test.answers("and the reason", linked, 0, "b/ adds nothing: its files are hard links counted in another row");
		const programAnswer empty = test.ft({"du", "a", "emptyd"});
		test.answers("an empty folder has a row", empty, 0, "   0%  0 files      emptyd/");
		test.check("without that reason", !empty.says("adds nothing"), empty.output);
		test.answers("nothing at all is still no result", test.ft({"du", "emptyd", "emptyd"}), 2, "holds no files");
		test.check("the entries of one folder that hold nothing are left out",
			!test.ft({"du", "."}).says("emptyd"));
	}

	void linksThatLeadNowhere(testCase& test) {
		test.write("a/f1", "hello\n");
		test.write("same/x", "hello\n");
		test.makeLink("nowhere", "a/broken");
		const std::string broken = test.pathOf("a/broken");
		const programAnswer apart = test.ft({"du", broken, test.pathOf("same")});
		test.check("a broken link overlaps nothing", apart.exit == 0 && !apart.says(OVERLAP), apart.all());
		test.answers("given twice it does", test.ft({"du", broken, broken, test.pathOf("same")}), 0, OVERLAP);
		test.answers("as does a file given by two spellings", test.ft({"du", "a/f1", "./a/f1"}), 0, OVERLAP);
	}

	void deletedFileStillOpen(testCase& test) {
		test.write("held", text::repeat("x", 5000));
		const int descriptor = ::open("held", O_RDONLY | O_CLOEXEC);
		if(descriptor < 0) test.stop("cannot open held");
		const startedProgram holder = startedProgram::sleeper({"du-holder"}, {.descriptors = {{3, descriptor}}});
		::close(descriptor);
		files::removeFile("held");
		const programAnswer answer = test.ft({"du", "/proc/" + holder.pidText() + "/fd/3"});
		test.check("a deleted file a process holds overlaps nothing",
			answer.exit == 0 && answer.says("5000 bytes in 1 file") && !answer.says(OVERLAP), answer.all());
	}

	// Folder in folder, until a path to one is longer than the system takes.
	void folderTooDeep(testCase& test) {
		constexpr int LEVELS = 2200;
		test.makeFolder("deep");
		if(::chdir("deep") != 0) test.stop("cannot enter deep");
		for(int level = 0; level < LEVELS; level++) {
			if(::mkdir("d", 0755) != 0 || ::chdir("d") != 0) test.stop("cannot make the folders");
		}
		test.write("f1", "x");
		if(::chdir(test.folder().c_str()) != 0) test.stop("cannot go back");
		const programAnswer answer = test.ft({"du", "deep"});
		test.check("a folder whose path is too long is not on another filesystem",
			!answer.says("other filesystems") && answer.says("could not read deep/d/"), answer.all());
	}

	const testGroup GROUP("files", {{"du answers every path given", everyPathAnswered},
		{"du of links that lead nowhere", linksThatLeadNowhere}, {"du of a deleted file", deletedFileStillOpen},
		{"du of folders too deep", folderTooDeep}});
}
