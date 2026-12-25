// Facts a caller would otherwise ask for in a second call: git's view of each listed path, and how long a process has
// run and where.
#include "fakeServers.h"
#include "folderCalls.h"
#include "gitRepository.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void writeRepository(testCase& test) {
		const gitRepository repository("repo");
		test.write("repo/a.txt", "one\n");
		test.write("repo/b.txt", "two\n");
		test.write("repo/.gitignore", "build/\n");
		repository.git({"add", "a.txt", "b.txt", ".gitignore"});
		repository.commit("first");
		test.write("repo/a.txt", "changed\n");
		test.write("repo/staged.txt", "new\n");
		repository.git({"add", "staged.txt"});
		test.write("repo/loose.txt", "loose\n");
		test.write("repo/build/out.bin", "x");
		test.write("repo/newdir/x.txt", "x\n");
	}

	void listedMarks(testCase& test) {
		writeRepository(test);
		const programAnswer run = test.ft({"ls", "repo"});
		test.check("ls marks what git sees as changed, untracked or ignored",
			regex::matches(R"(~  repo/a\.txt  \[modified\]$~m)", run.output)
			&& regex::matches(R"(~  repo/staged\.txt  \[staged\]$~m)", run.output)
			&& regex::matches(R"(~  repo/loose\.txt  \[untracked\]$~m)", run.output)
			&& regex::matches(R"(~  repo/build/  \[ignored\]$~m)", run.output)
			&& regex::matches(R"(~  repo/newdir/  \[untracked\]$~m)", run.output), run.all());
		test.check("ls leaves a clean tracked file unmarked", regex::matches(R"(~  repo/b\.txt$~m)", run.output), run.output);
		const programAnswer ignored = test.ft({"ls", "repo/build"});
		test.check("ls marks a file inside an ignored folder",
			regex::matches(R"(~  repo/build/out\.bin  \[ignored\]$~m)", ignored.output), ignored.all());
	}

	void statLines(testCase& test) {
		writeRepository(test);
		test.write("apart.txt", "hello\n");
		const programAnswer changed = test.ft({"stat", "--detail", "repo/a.txt"});
		test.check("stat says what git sees of a file", regex::matches(R"(~^git\s+modified$~m)", changed.output),
			changed.all());
		const programAnswer clean = test.ft({"stat", "--detail", "repo/b.txt"});
		test.check("stat adds no git line for a clean tracked file",
			clean.exit == 0 && !regex::matches("~^git ~m", clean.output), clean.all());
		const programAnswer folder = test.ft({"stat", "--detail", "repo"});
		test.check("stat of a folder counts the changes inside it",
			regex::matches(R"(~^git\s+4 changed paths inside$~m)", folder.output), folder.all());
		const programAnswer outside = test.ft({"stat", "--detail", "apart.txt"});
		test.check("stat outside a repository adds no git line",
			outside.exit == 0 && !regex::matches("~^git ~m", outside.output), outside.all());
	}

	void processContext(testCase& test) {
		const startedProgram napper = startedProgram::sleeper({"ft-context"});
		const programAnswer killed = folderCalls::ft(test, {"kill", "--dry", napper.pidText()});
		test.check("kill names how long a target has run and where", killed.exit == 0 && regex::matches("~^pid "
			+ napper.pidText() + R"( would be sent TERM: .* \(up \d+s in \.\)$~m)", killed.output), killed.all());
		const loopbackSocket held;
		const programAnswer port = test.ft({"port", "--port", held.portText()});
		test.check("port names how long its holder has run and its folder", port.exit == 0
			&& port.says("; pid " + std::to_string(::getpid()) + " up ") && port.says(" in " + test.folder()), port.all());
	}

	const testGroup GROUP("unit", {{"git marks in ls", listedMarks}, {"git line of stat", statLines},
		{"kill and port name how long and where", processContext}});
}
