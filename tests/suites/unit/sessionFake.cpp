#include "sessionFake.h"

#include "testEnvironment.h"

namespace {
	// ft is not run in a $(...): the shell under it would have the same name, and be the session's top process for ft.
	const std::string SCRIPT = R"sh(marker=$1
ft=$2
shift 2
startOrphan() {
	(/bin/sh -c 'sleep 60; exit' "$1" > /dev/null 2>&1 & echo $!)
}
/bin/sh -c 'sleep 60; exit' "$marker-child" > /dev/null 2>&1 &
child=$!
orphan=$(startOrphan "$PWD/$marker-orphan")
beside=$(cd / && startOrphan "$OLDPWD-other/data")
below=$(cd / && startOrphan "/mnt$OLDPWD/data")
for pid in $child $orphan $beside $below; do
	until grep -qa '^/bin/sh' "/proc/$pid/cmdline"; do sleep 0.01; done
done
"$ft" "$@" > answer.txt 2> errors.txt
echo "$? $$ $child $orphan $beside $below"
cat answer.txt errors.txt
kill $child $orphan $beside $below
)sh";
}

fakeSession fakeSession::running(testCase& test, const std::string& marker, const Strings& ftArguments) {
	const std::string folder = test.newFolder();
	test.write(folder + "/fakeSession.sh", SCRIPT);
	Strings command = {"/bin/bash", "-c", "exec -a claude /bin/bash fakeSession.sh \"$@\"", "bash", marker,
		builtPrograms::path("ft")};
	command.insert(command.end(), ftArguments.begin(), ftArguments.end());
	const programAnswer answer = programAnswer::of(command,
		{.folder = folder, .environment = testEnvironment::with({{"FAKE_SESSION_MARK", "yes"}})});
	fakeSession session;
	session.report = answer.all();
	const Strings told = text::split(" ", answer.verdict());
	if(told.size() != 6) return session;
	session.exit = static_cast<int>(text::toInteger(told[0]));
	session.root = told[1];
	session.child = told[2];
	session.orphan = told[3];
	session.strangers = {told[4], told[5]};
	session.output = answer.rows();
	return session;
}
