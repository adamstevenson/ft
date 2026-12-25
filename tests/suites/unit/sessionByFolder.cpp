// ft ps --mine --pattern finds a process by its working directory, as ps does without --mine.
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <unistd.h>

namespace {
	// A session with a child and an orphan that run in a folder of their own and do not name it.
	const std::string SCRIPT = R"sh(folder=$1
mkdir "$folder"
(cd "$folder" && exec sleep 60) > /dev/null 2>&1 &
child=$!
orphan=$(cd "$folder" && (sleep 61 > /dev/null 2>&1 & echo $!))
for pid in $child $orphan; do
	until grep -qa '^sleep' "/proc/$pid/cmdline"; do sleep 0.01; done
done
echo "$child $orphan"
"$2" ps --mine --pattern "$3"
kill $child $orphan
)sh";

	void byFolder(testCase& test) {
		const std::string folder = "ft-mine-" + std::to_string(::getpid());
		test.write("session.sh", SCRIPT);
		const programAnswer run = programAnswer::of({"/bin/bash", "-c",
			"exec -a claude /bin/bash session.sh \"$@\"", "bash",
			folder, builtPrograms::path("ft"), folder.substr(0, folder.size() - 1) + "[" + folder.back() + "]"});
		const Strings pids = text::split(" ", run.verdict());
		if(pids.size() != 2) test.stop("no session: " + run.all());
		test.check("ps --mine lists a process whose folder matches and says what matched",
			regex::matches("~^\\s*" + pids[0] + "\\s.*sleep 60  \\[matched cwd \\S+" + folder + "\\]$~m", run.output),
			run.all());
		test.check("and an orphan whose folder does", run.says("! pid " + pids[1] + " was orphaned"), run.all());
	}

	const testGroup GROUP("unit", {{"ps of a session by folder", byFolder}});
}
