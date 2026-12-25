// Processes told apart by the folder they work in: ft kill with a base, and the listings that name who works there.
#include "files.h"
#include "folderCalls.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <csignal>
#include <unistd.h>

namespace {
	// Its parent ends at once, so it descends from no session and only its folder tells whose it is.
	void startDetached(const std::string& folder, const Strings& command) {
		Strings detached = {"setsid", "--fork"};
		detached.insert(detached.end(), command.begin(), command.end());
		programAnswer::of(detached, {.folder = folder});
	}

	// The process that works in the folder, once there is one; 0 when none appears.
	pid_t workingIn(const std::string& folder) {
		pid_t found = 0;
		waitFor([&]() {
			for(const std::string& link : files::matching("/proc/[0-9]*/cwd")) {
				if(files::linkTarget(link) != folder) continue;
				found = static_cast<pid_t>(text::toInteger(files::nameOf(files::folderOf(link))));
				return true;
			}
			return false;
		});
		return found;
	}

	bool runs(pid_t pid) {
		return files::exists("/proc/" + std::to_string(pid));
	}

	void end(pid_t pid) {
		if(pid > 0) ::kill(pid, SIGKILL);
	}

	void killByFolder(testCase& test) {
		const std::string marker = "ft-kill-scope-" + std::to_string(::getpid());
		test.makeFolder("a");
		test.makeFolder("b");
		for(const std::string folder : {"a", "b"}) {
			startDetached(folder, {"python3", "-c", "import time; time.sleep(30)", marker + "-" + folder});
		}
		const pid_t inA = workingIn(test.pathOf("a"));
		const pid_t inB = workingIn(test.pathOf("b"));
		if(inA == 0 || inB == 0) test.stop("no detached process to end");
		const std::string base = test.pathOf("b");
		const programAnswer near = test.ft(folderCalls::basedOn(base, {"kill", "--pattern", marker}));
		test.check("kill with a base ends the process running there", near.exit == 0
			&& text::startsWith(near.output, "ended 1 process; spared ") && !runs(inB), near.all());
		test.check("kill with a base spares a process of another directory and says where it runs", runs(inA)
			&& near.says("pid " + std::to_string(inA) + " spared, other directory (runs in " + test.pathOf("a") + ")")
			&& near.says("everywhere"), near.all());
		const programAnswer everywhere = test.ft(folderCalls::basedOn(base, {"kill", "--everywhere", "--pattern", marker}));
		test.check("kill everywhere ends the other directory's process too", everywhere.exit == 0
			&& text::startsWith(everywhere.output, "ended 1 process") && !runs(inA), everywhere.all());
		end(inA);
		end(inB);
	}

	void namedInListings(testCase& test) {
		test.write("app.conf", "port = 1\n");
		test.makeFolder("stuck");
		test.makeFolder("ok");
		startDetached("stuck", {"sleep", "60"});
		startDetached("ok", {"sleep", "61"});
		const pid_t inStuck = workingIn(test.pathOf("stuck"));
		const pid_t inOk = workingIn(test.pathOf("ok"));
		const programAnswer listed = folderCalls::ft(test, {"ls", test.folder()});
		test.check("ls names the processes outside this session working under the folder, each with its folder and the words"
			" its command line does not share", listed.exit == 0
			&& listed.says("2 running processes, outside this session, work in or name")
			&& listed.says("pid " + std::to_string(inStuck) + " in stuck: … 60")
			&& listed.says("pid " + std::to_string(inOk) + " in ok: … 61"), listed.all());
		const programAnswer found = test.ft({"find", "--name", "*.conf", test.folder()});
		test.check("find names them too", found.says("work in or name"), found.all());
		end(inStuck);
		end(inOk);
	}

	void ownChild(testCase& test) {
		test.write("quiet/a.txt", "x\n");
		const startedProgram child({"sleep", "30"}, {.folder = "quiet"});
		workingIn(test.pathOf("quiet"));
		const programAnswer listed = test.ft({"ls", "quiet"});
		test.check("a process this session started is no process the folder belongs to",
			listed.exit == 0 && !listed.says("running process"), listed.all());
	}

	const testGroup GROUP("unit", {{"kill by the folder worked in", killByFolder},
		{"processes named in a listing", namedInListings}, {"processes of this session in a listing", ownChild}});
}
