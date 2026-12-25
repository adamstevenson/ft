// newer and older given a file: its time to the nanosecond, and the file in the folder the call works in.
#include "testCase.h"

#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>

namespace {
	// The first second of 2026-12-01 in UTC.
	constexpr long long DAY = 1796083200;
	constexpr long HALF_A_SECOND = 500000000;

	void writeDated(testCase& test, const std::string& name, long nanoseconds) {
		test.write(name, "x");
		const struct timespec moment = {DAY, nanoseconds};
		const struct timespec times[2] = {moment, moment};
		if(::utimensat(AT_FDCWD, name.c_str(), times, 0) != 0) test.stop("cannot set the time of " + name);
	}

	void writeInOneSecond(testCase& test) {
		writeDated(test, "built/marker", HALF_A_SECOND);
		writeDated(test, "built/before", HALF_A_SECOND - 1);
		writeDated(test, "built/after", HALF_A_SECOND + 1);
	}

	void withinOneSecond(testCase& test) {
		writeInOneSecond(test);
		const programAnswer newer = test.ft({"find", "--newer", "built/marker", "built"});
		test.answers("find lists what was written after the marker in its second", newer, 0, "built/after");
		test.answers("and nothing else", newer, 0, "1 file, 1 byte");
		const programAnswer older = test.ft({"find", "--older", "built/marker", "built"});
		test.answers("and what was written before it", older, 0, "built/before");
		test.answers("and nothing else either", older, 0, "1 file, 1 byte");
		test.answers("a day holds the files of its first second",
			test.ft({"find", "--newer", "2026-12-01T00:00:00Z", "--older", "2026-12-02T00:00:00Z", "built"}), 0,
			"3 files");
		test.answers("du counts by the same time", test.ft({"du", "--newer", "built/marker", "built"}), 0,
			"1 byte in 1 file changed since");
		const programAnswer listed = test.ft({"ls", "--newer", "built/marker", "built"});
		test.check("ls lists by it too", listed.exit == 0 && listed.says("after") && !listed.says("before"), listed.all());
	}

	void emptyTimes(testCase& test) {
		test.write("a", "x");
		for(const Strings& call : {Strings{"find", "--newer"}, Strings{"find", "--older"}, Strings{"du", "--newer"},
			Strings{"ls", "--newer"}}) {
			test.answers("an empty " + text::join(" ", call) + " is refused", test.ft({call[0], call[1], "", "."}), 1,
				call[1] + " is empty");
		}
	}

	void markerInTheBase(testCase& test) {
		writeInOneSecond(test);
		const std::string elsewhere = test.newFolder();
		const std::string built = test.pathOf("built");
		const programOptions there = {.folder = elsewhere};
		test.answers("find looks for the marker in the base",
			test.ft({"--relative-to", built, "find", "--newer", "marker", built}, there), 0, "1 file, 1 byte");
		test.answers("du does", test.ft({"--relative-to", built, "du", "--newer", "marker", built}, there), 0,
			"1 byte in 1 file changed since");
		test.answers("ls does", test.ft({"--relative-to", built, "ls", "--newer", "marker", built}, there), 0, "after");
		test.write(elsewhere + "/stray", "x");
		test.answers("and takes none that lies in the server's own folder",
			test.ft({"--relative-to", built, "find", "--newer", "stray", built}, there), 1,
			"--newer names stray, which is not in " + built);
		test.answers("an age is still one", test.ft({"--relative-to", built, "find", "--older", "1s", built}, there), 0,
			"3 files");
	}

	const testGroup GROUP("files", {{"files written in the second of a marker", withinOneSecond},
		{"a marker file in the base", markerInTheBase}, {"times that are empty", emptyTimes}});
}
