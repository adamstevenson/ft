// A path given by name that is there and is no file to read: the answer says what it is.
#include "files.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void otherKinds(testCase& test) {
		test.makePipe("pipe");
		for(const Strings& reading : std::vector<Strings>{Strings{"grep", "foo", "pipe"}, Strings{"show", "pipe"}}) {
			const programAnswer refused = test.ft(reading);
			test.check(reading[0] + " says that a named pipe is one", refused.exit == 1
				&& refused.complains("pipe is a named pipe, and a regular file is needed")
				&& !refused.complains("no such file"), refused.all());
		}
		test.answers("and so for a device", test.ft({"grep", "foo", "/dev/null"}), 1,
			"/dev/null is a character device, and a regular file is needed");
		test.answers("the output of a command is told how to be read",
			programAnswer::ofShell("echo foo | " + builtPrograms::path("ft") + " grep foo /dev/stdin"), 1,
			"save what comes through it in a file first");
		test.answers("a file that is not there is still no such file", test.ft({"grep", "foo", "none.txt"}), 1,
			"no such file: none.txt");
	}

	void closedFolder(testCase& test) {
		if(::getuid() == 0) return;
		test.write("closed/held.txt", "foo\n");
		files::setMode("closed", 0);
		const programAnswer refused = test.ft({"grep", "foo", "closed/held.txt"});
		files::setMode("closed", 0700);
		test.check("a file in a folder that may not be entered is not called missing", refused.exit == 1
			&& refused.complains("cannot read: closed/held.txt: Permission denied") && !refused.complains("no such file"),
			refused.all());
	}
}

const testGroup GROUP("search", {{"other kinds given by name", otherKinds}, {"a closed folder", closedFolder}});
