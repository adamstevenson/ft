// The rotations of a log: those a search left out, and the order of those listed.
#include "files.h"
#include "hash.h"
#include "searchChecks.h"
#include "testArchives.h"

namespace {
	void leftOut(testCase& test) {
		test.write("logs/app.log", "ERROR now\n");
		test.write("logs/app.log.1", "ERROR a\nERROR b\n");
		test.write("logs/app.log.2.gz", testArchives::gzip("ERROR c\n"));
		test.answers("rotations left out are named", test.ft({"grep", "ERROR", "logs/app.log"}), 0,
			"logs/ also holds app.log.1, app.log.2.gz, older rotations of app.log not searched (3 more matching lines, 4 with");
		test.makeLink("app.log.1", "logs/older");
		test.answers("one searched through a link is not", test.ft({"grep", "ERROR", "logs/app.log", "logs/older"}), 0,
			"logs/ also holds app.log.2.gz, older rotations of app.log not searched (1 more matching line");
		test.write("logs/app.log.3.gz", text::part(testArchives::gzip(hash::randomHex(4000)), 0, 900));
		test.write("logs/app.log.4", "ERROR d\n");
		files::setMode("logs/app.log.4", 0);
		test.answers("one that cannot be read stops no search", test.ft({"grep", "ERROR", "logs/app.log"}), 0,
			"1 matching line in logs/app.log");
	}

	void largeOne(testCase& test) {
		test.write("large/app.log", "ERROR now\n");
		test.write("large/app.log.1", text::repeat("a line of the log\nERROR then\n", 100000));
		test.answers("a large one is counted by several threads", test.ft({"grep", "ERROR", "large/app.log"}), 0,
			"(100000 more matching lines");
	}

	// The rotations of one log, numbered and dated.
	void ordered(testCase& test) {
		Strings rotations = {"rotated/app.log"};
		test.write("rotated/app.log", "2026-12-05T00:00:00Z ERROR now\n");
		for(int number = 1; number <= 14; number++) {
			const std::string digits = std::to_string(number);
			const std::string day = text::padLeft(digits, 2, '0');
			rotations.push_back("rotated/app.log." + digits);
			test.write(rotations.back(), "2026-12-01T03:00:00Z ERROR " + digits + "\n");
			rotations.push_back("rotated/app.log-202611" + day);
			test.write(rotations.back(), "2026-11-" + day + "T03:00:00Z ERROR " + digits + "\n");
		}
		const programAnswer unordered = test.ft({"show", "--listed", text::join("\n", rotations), "rotated/app.log"});
		test.same("numbers and dates give no order", Strings{std::to_string(unordered.exit), text::trim(unordered.all())},
			Strings{"0", "rotated/app.log: lines 1-1 of 1 (end of file)\n1:2026-12-05T00:00:00Z ERROR now"});
		test.answers("dates alone do",
			test.ft({"show", "--listed", "rotated/app.log-20261102\nrotated/app.log-20261101", "rotated/app.log"}), 0,
			"oldest first: app.log-20261101, app.log-20261102, app.log; the earliest ERROR in these 3 files is "
			"rotated/app.log-20261101:1");
	}

	const testGroup GROUP("search", {{"rotations left out", leftOut}, {"a large rotation left out", largeOne},
		{"the order of rotations", ordered}});
}
