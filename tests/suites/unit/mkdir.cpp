// ft mkdir: what it creates, what it counts, and what it refuses.
#include "files.h"
#include "testCase.h"

namespace {
	void creates(testCase& test) {
		const programAnswer deep = test.ft({"--relative-to", test.folder(), "mkdir", test.pathOf("made/a/b")},
			{.folder = "/"});
		test.check("mkdir creates the parents and counts the new folders", deep.exit == 0 && files::isFolder("made/a/b")
			&& deep.output == "created made/a/b (3 new folders); done, no need to check\n", deep.all());
		const programAnswer rest = test.ft({"mkdir", "made/a/b", "made/c"});
		test.check("mkdir says when a folder already existed, and creates the rest", rest.exit == 0
			&& files::isFolder("made/c")
			&& rest.output == "1 folder created for 2 paths; done, no need to check\nmade/a/b already existed\n"
				"created made/c (1 new folder)\n", rest.all());
		const programAnswer shared = test.ft({"mkdir", "shared/x", "shared/y"});
		test.check("mkdir counts a parent that several paths share once, for the path that made it", shared.exit == 0
			&& files::isFolder("shared/x") && files::isFolder("shared/y")
			&& shared.output == "3 folders created for 2 paths; done, no need to check\ncreated shared/x (2 new folders)\n"
				"created shared/y (1 new folder)\n", shared.all());
		const programAnswer outer = test.ft({"mkdir", "outer/inner", "outer"});
		test.check("mkdir takes a path that an earlier path of the call already made", outer.exit == 0
			&& files::isFolder("outer/inner")
			&& outer.output == "2 folders created for 2 paths; done, no need to check\ncreated outer/inner (2 new folders)\n"
				"created outer with an earlier path\n", outer.all());
	}

	void refusesFiles(testCase& test) {
		test.write("made/plain.txt", "x\n");
		const programAnswer taken = test.ft({"mkdir", "made/fresh", "made/plain.txt"});
		test.check("mkdir refuses a path that is a file, and creates nothing", taken.exit == 1
			&& taken.complains("plain.txt is a file") && !files::isFolder("made/fresh"), taken.errors);
		const programAnswer under = test.ft({"mkdir", "made/plain.txt/inner"});
		test.check("mkdir refuses a path under a file", under.exit == 1 && under.complains("plain.txt is a file"),
			under.errors);
	}

	const testGroup GROUP("unit", {{"mkdir", creates}, {"mkdir on files", refusesFiles}});
}
