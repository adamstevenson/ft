// ft cp: files and folders, what it counts, and what it does where files are already.
#include "files.h"
#include "testCase.h"

namespace {
	void writeSource(testCase& test) {
		test.write("cp/src/run.sh", "#!/bin/sh\n", 0750);
		test.write("cp/src/sub/n.txt", "note\n");
		test.makeLink("n.txt", "cp/src/sub/n.link");
	}

	void oneFile(testCase& test) {
		writeSource(test);
		const programAnswer copied = test.ft({"--relative-to", test.folder(), "cp", test.pathOf("cp/src/run.sh"),
			test.pathOf("cp/run2.sh")}, {.folder = "/"});
		const auto copy = files::status("cp/run2.sh");
		test.check("cp copies a file, keeps its mode and says what it copied", copied.exit == 0
			&& files::isFile("cp/src/run.sh") && copy && (copy->st_mode & 0777) == 0750
			&& copied.output == "copied cp/src/run.sh to cp/run2.sh (1 file, 10 bytes); done, no need to check\n", copied.all());
		const programAnswer refused = test.ft({"cp", "cp/src/sub/n.txt", "cp/run2.sh"});
		test.check("cp refuses to overwrite and names the file", refused.exit == 1 && refused.complains("run2.sh")
			&& test.read("cp/run2.sh") == "#!/bin/sh\n", refused.errors);
		const programAnswer forced = test.ft({"cp", "--force", "cp/src/sub/n.txt", "cp/run2.sh"});
		test.check("cp --force replaces the file", forced.exit == 0 && test.read("cp/run2.sh") == "note\n"
			&& forced.says("replaced 1 existing file"), forced.all());
	}

	void folders(testCase& test) {
		writeSource(test);
		const programAnswer copied = test.ft({"cp", "cp/src", "cp/dst"});
		test.check("cp copies a folder recursively and counts files, folders and bytes", copied.exit == 0
			&& files::isFile("cp/dst/sub/n.txt") && files::isFolder("cp/src/sub")
			&& copied.output == "copied cp/src/ to cp/dst/ (2 files, 1 link, 2 folders, 15 bytes); done, no need to check\n"
				"note: to tell later which files under cp/src changed, ft_diff file=\"cp/dst\" against=\"cp/src\" compares "
				"the two folders file by file by their bytes; sizes and modified times in two listings can match for a file "
				"whose bytes changed\n",
			copied.all());
		test.check("cp copies a symlink inside a folder as a symlink", files::linkTarget("cp/dst/sub/n.link") == "n.txt");
		const programAnswer intoItself = test.ft({"cp", "cp/src", "cp/src/sub"});
		test.check("cp refuses to copy a folder into itself", intoItself.exit == 1 && intoItself.complains("into itself")
			&& !files::exists("cp/src/sub/src"), intoItself.errors);
	}

	void severalPaths(testCase& test) {
		writeSource(test);
		test.write("cp/dst/run.sh", "#!/bin/sh\n", 0750);
		test.write("cp/dst/sub/n.txt", "changed\n");
		test.makeLink("n.txt", "cp/dst/sub/n.link");
		test.makeFolder("cp/into");
		const programAnswer copied = test.ft({"cp", "cp/dst", "cp/src/sub", "cp/into"});
		test.check("cp of several paths into a folder", copied.exit == 0 && files::isFile("cp/into/dst/sub/n.txt")
			&& files::isFile("cp/into/sub/n.txt") && text::startsWith(copied.output, "copied 2 paths into cp/into/"),
			copied.all());
		const programAnswer refused = test.ft({"cp", "cp/src", "cp/dst", "cp/into"});
		test.check("cp into a folder that already has the files refuses, naming each one it would overwrite",
			refused.exit == 1 && refused.complains("cp/into/dst/sub/n.txt") && !refused.complains("cp/into/sub")
			&& test.read("cp/into/dst/sub/n.txt") == "changed\n", refused.errors);
		const programAnswer merged = test.ft({"cp", "--force", "cp/src/sub", "cp/into/dst"});
		test.check("cp --force merges into an existing folder, replacing its files", merged.exit == 0
			&& test.read("cp/into/dst/sub/n.txt") == "note\n" && merged.says("merged"), merged.all());
	}

	const testGroup GROUP("unit", {{"cp of a file", oneFile}, {"cp of a folder", folders},
		{"cp of several paths", severalPaths}});
}
