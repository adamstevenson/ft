// ft chmod: octal and symbolic modes, whole folders, and the modes it refuses.
#include "files.h"
#include "recordMode.h"
#include "testCase.h"

namespace {
	mode_t modeOf(const std::string& path) {
		const auto status = files::status(path);
		if(!status) return 0;
		return status->st_mode & 07777;
	}

	void oneFile(testCase& test) {
		test.write("chmod/run.sh", "#!/bin/sh\n", 0644);
		const programAnswer octal = test.ft({"--relative-to", test.folder(), "chmod", "755", test.pathOf("chmod/run.sh")},
			{.folder = "/"});
		test.check("chmod sets an octal mode and says before and after in words", octal.exit == 0
			&& modeOf("chmod/run.sh") == 0755 && octal.output == "chmod/run.sh: rw-r--r-- 644 → rwxr-xr-x 755 (adds execute for "
				"owner, group and others); done, no need to check\n", octal.all());
		const programAnswer symbolic = test.ft({"chmod", "go-rx,u-x", "chmod/run.sh"});
		test.check("chmod takes a symbolic mode", symbolic.exit == 0 && modeOf("chmod/run.sh") == 0600
			&& symbolic.says("rw------- 600"), symbolic.all());
		const programAnswer again = test.ft({"chmod", "600", "chmod/run.sh"});
		test.check("chmod says when a path already has the mode", again.exit == 0 && again.says("already rw------- 600"),
			again.all());
		const programAnswer everyone = test.ft({"chmod", "777", "chmod/run.sh"});
		test.check("chmod refuses a world-writable result and changes nothing", everyone.exit == 1
			&& everyone.complains("world-writable") && everyone.complains("force") && modeOf("chmod/run.sh") == 0600,
			everyone.errors);
		const programAnswer others = test.ft({"chmod", "o+w", "chmod/run.sh"});
		test.check("chmod refuses o+w", others.exit == 1 && modeOf("chmod/run.sh") == 0600, others.errors);
		const programAnswer forced = test.ft({"chmod", "--force", "666", "chmod/run.sh"});
		test.check("chmod --force allows a world-writable mode", forced.exit == 0 && modeOf("chmod/run.sh") == 0666,
			forced.all());
		const programAnswer unread = test.ft({"chmod", "u+q", "chmod/run.sh"});
		test.check("chmod refuses a mode it cannot read", unread.exit == 1 && unread.complains("u+q"), unread.errors);
		const programAnswer missing = test.ft({"chmod", "755", "chmod/ghost"});
		test.check("chmod of a missing path is an error", missing.exit == 1 && missing.complains("ghost"), missing.errors);
		const recordedCall record = recordedCall::of(test, {"chmod", "640", test.pathOf("chmod/run.sh")}, {.folder = "/"});
		test.check("chmod --records data is path TAB new mode", record.data == test.pathOf("chmod/run.sh") + "\t640\n",
			record.printed);
	}

	void folders(testCase& test) {
		test.makeFolder("chmod/tree", 0775);
		test.makeFolder("chmod/tree/sub", 0775);
		test.write("chmod/tree/a.txt", "a\n", 0664);
		test.write("chmod/tree/sub/b.txt", "b\n", 0644);
		const programAnswer run = test.ft({"chmod", "--recursive", "go-w", "chmod/tree"});
		test.check("chmod --recursive changes a folder and everything in it, with a count", run.exit == 0
			&& text::startsWith(run.output, "changed 3 of 4 paths under chmod/tree/") && modeOf("chmod/tree/sub") == 0755
			&& modeOf("chmod/tree/a.txt") == 0644, run.all());
		const programAnswer locking = test.ft({"chmod", "--recursive", "644", "chmod/tree"});
		test.check("chmod refuses to take execute off folders, which would lock them", locking.exit == 1
			&& locking.complains("execute") && locking.complains("X") && modeOf("chmod/tree/sub") == 0755, locking.errors);
	}

	const testGroup GROUP("unit", {{"chmod of a file", oneFile}, {"chmod of a folder", folders}});
}
