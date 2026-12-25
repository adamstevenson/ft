// make after a change of the compiler, of an option or of a library, and the folders make cannot install into.
#include "files.h"
#include "toySources.h"

namespace {
	// A compiler whose version and static libraries the test decides.
	const std::string COMPILER = R"TEXT(#!/bin/sh
folder=$(dirname "$0")
case $1 in
	--version) cat "$folder/version" ;;
	-print-file-name=libstdc++.a) echo libstdc++.a ;;
	-print-file-name=*) echo "$folder/library.a" ;;
	*) exec c++ "$@" ;;
esac
)TEXT";

	bool compiles(const programAnswer& run) {
		return run.exit == 0 && run.says(" -c -o build/obj/programs/ft-hook.o");
	}

	void changedTools(testCase& test) {
		const toySources sources(test);
		test.write("tools/compiler", COMPILER, 0755);
		const std::string compiler = "CXX=" + test.pathOf("tools/compiler");
		test.write("tools/version", "compiler 13\n");
		test.write("tools/library.a", "!<arch>\n");
		const Strings command = {"PARTS=hook", compiler};
		programAnswer run = sources.make(command);
		test.check("the first time all is compiled", compiles(run), run.all());
		run = sources.make(command);
		test.check("the second time nothing is", run.exit == 0 && run.says("Nothing to be done"), run.all());

		test.write("tools/version", "compiler 14\n");
		run = sources.make(command);
		test.check("a new version of the compiler gets no object of the old one", compiles(run), run.all());

		test.same("an update of a library",
			programAnswer::ofShell("ar rcs tools/library.a sources/build/obj/support/programVersion.o").exit, 0);
		run = sources.make(command);
		test.check("is built in", compiles(run), run.all());
		run = sources.make(command);
		test.check("once", run.exit == 0 && run.says("Nothing to be done"), run.all());

		run = sources.make({"PARTS=hook", compiler, "OPTIMIZE=-O1"});
		test.check("an option that is given holds for every object", compiles(run), run.all());
		run = sources.make({"PARTS=hook", compiler, "OPTIMIZE=-O1", "clean", "all"});
		test.check("cleaning first is fine", compiles(run), run.all());
	}

	void onlyWhenBuilding(testCase& test) {
		const toySources sources(test);
		test.same("make uninstall", sources.make({"uninstall"}).exit, 0);
		test.check("makes no build folder", !files::exists(sources.folder() + "/build"));
	}

	void foldersThatAreRefused(testCase& test) {
		const toySources sources(test);
		for(const std::string name : {"a$bc", "a`b", "a\"b", "a\\b"}) {
			const programAnswer run = sources.run("install.sh", {"--prefix", test.pathOf(name), "--parts=hook"});
			test.check(name + " is refused before the build", run.exit == 1 && run.complains("--prefix")
				&& !files::exists(sources.folder() + "/build"), run.all());
		}
		test.answers("make refuses a ~ that the shell left",
			sources.make({"install", "PREFIX=~/apps", "PARTS=hook"}), 2, "the shell did not expand");
		test.check("and makes no folder of that name", !files::exists(sources.folder() + "/~"));
	}

	const testGroup GROUP("install", {{"building again after a change of the tools", changedTools},
		{"no build folder without a build", onlyWhenBuilding}, {"folders that are refused", foldersThatAreRefused}});
}
