// What ft wait once took for gone, and how long it once waited past its timeout.
#include "fakeServers.h"
#include "testCase.h"
#include "wallClock.h"

#include <sys/stat.h>
#include <unistd.h>

namespace {
	void hiddenPaths(testCase& test) {
		if(::getuid() == 0) return;
		test.write("closed/lock", "1");
		::chmod(test.pathOf("closed").c_str(), 0);
		const std::string reason = "closed/lock cannot be looked at: Permission denied";
		test.answers("wait does not take a file it may not look at for gone",
			test.ft({"wait", "--gone", "closed/lock", "--timeout", "0"}), 2, reason);
		test.answers("nor for one that does not exist yet",
			test.ft({"wait", "--file", "closed/lock", "--timeout", "0"}), 2, reason);
		::chmod(test.pathOf("closed").c_str(), 0700);
	}

	void danglingLink(testCase& test) {
		test.makeLink("nowhere", "dangling");
		test.answers("a symlink that leads nowhere is not gone",
			test.ft({"wait", "--gone", "dangling", "--timeout", "0"}), 2, "still exists");
		test.answers("a path below a file is gone",
			test.ft({"wait", "--gone", "/dev/null/x", "--timeout", "0"}), 0, "is gone");
	}

	void silentSite(testCase& test) {
		const fakeServer silent([](servedConnection&) { wallClock::sleep(60); });
		const programAnswer run = test.ft({"wait", "--http", silent.url() + "/", "--timeout", "1"});
		test.check("wait for an http answer keeps to its timeout", run.exit == 2 && run.seconds < 20,
			std::to_string(run.seconds) + " seconds: " + run.all());
	}

	const testGroup GROUP("defects", {{"wait on hidden paths", hiddenPaths},
		{"wait on a dangling symlink", danglingLink}, {"wait on a silent site", silentSite}});
}
