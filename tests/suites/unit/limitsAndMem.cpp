// ft limits and ft mem: how much of its limits a process uses, and where memory goes.
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void limits(testCase& test) {
		startedProgram crowded({"/bin/bash", "-c", "ulimit -n 20; "
			"for number in {3..17}; do eval \"exec $number< /dev/null\"; done; echo ready; read line"}, {.isSpokenTo = true});
		crowded.line();
		const programAnswer run = test.ft({"limits", "--pid", crowded.pidText()});
		test.check("limits warns when use is above 80% of a limit", run.exit == 0
			&& regex::matches("~open files 1\\d of 20: near the limit~", run.output), run.all());
		test.check("limits shows use beside the soft and hard limits",
			regex::matches("~^open files\\s+1\\d\\s+20\\s+20$~m", run.output)
			&& regex::matches("~^stack size\\s+\\S+\\s+\\S+\\s+\\S+~m", run.output)
			&& regex::matches("~^address space\\s+[\\d.]+(KB|MB|GB)\\s~m", run.output), run.output);
		const programAnswer own = test.ft({"limits", "--pid", std::to_string(::getpid())});
		test.check("limits says so when no limit is close", own.exit == 0 && own.says("no limit is above 80% in use"),
			own.all());
	}

	void mem(testCase& test) {
		const programAnswer run = test.ft({"mem", "--limit", "3"});
		test.check("mem opens with available memory and swap in one sentence", run.exit == 0
			&& regex::matches("~^memory: \\S+ of \\S+ available \\(\\d+%\\); swap \\S+ of \\S+ used\\.~", run.output),
			run.all());
		test.check("mem lists the top processes by resident memory, capped by limit",
			regex::count("~^\\s*\\d+\\s+[\\d.]+(B|KB|MB|GB)\\s~m", run.output) == 3 && run.says("the top 3 of "), run.output);
		const programAnswer own = test.ft({"mem", "--pid", std::to_string(::getpid())});
		test.check("mem --pid breaks down one process", own.exit == 0
			&& regex::matches("~resident \\S+ \\(anon \\S+, file \\S+, shared \\S+\\), swap \\S+.*, 1 thread~", own.output),
			own.all());
		const programAnswer gone = test.ft({"mem", "--pid", "4194000"});
		test.check("mem --pid of a pid that is not running exits 2", gone.exit == 2
			&& gone.says("no process with pid 4194000"), gone.all());
	}

	const testGroup GROUP("unit", {{"limits", limits}, {"mem", mem}});
}
