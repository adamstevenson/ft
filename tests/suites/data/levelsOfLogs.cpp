// Which lines of a log count at which level, and which of them say why an entry is an ERROR.
#include "testCase.h"

namespace {
	void phpTimeZones(testCase& test) {
		const Strings zones = {"America/Indiana/Indianapolis", "America/Port-au-Prince", "Etc/GMT+1", "EST", "+02:00",
			"Europe/London", "UTC"};
		std::string log = "[08-Dec-2026 22:18:50] PHP Warning:  no zone\n";
		for(const std::string& zone : zones) log += "[08-Dec-2026 22:18:51 " + zone + "] PHP Fatal error:  boom\n";
		test.write("php.log", log);
		test.answers("a PHP error counts in every time zone", test.ft({"tail", "php.log"}), 0,
			"levels: 7 PHP Fatal, 1 PHP Warning\nlast PHP Fatal (line 8): PHP Fatal error:  boom\n");
		test.write("bare.log", "08-Dec-2026 22:18:51 ERROR disk full\n");
		test.answers("a word after a time without brackets is the level", test.ft({"tail", "bare.log"}), 0,
			"levels: 1 ERROR\n");
	}

	void levelsInsideValues(testCase& test) {
		test.write("json.log", "{\"msg\":\"set log level=error for app\",\"level\":\"info\"}\n"
			"{\"level\":\"info\",\"msg\":\"ok\"}\n"
			"{\"level\":30,\"time\":1,\"msg\":\"changed log level: error\"}\n"
			"{\"msg\":\"user set level: error\",\"severity\":\"info\"}\n"
			"2026-12-08 22:18:51 {\"msg\":\"level=error\",\"level\":\"warn\"}\n"
			"{ \"msg\": \"a\", \"level\": \"Error\" }\n");
		test.answers("a JSON line counts at the level its key gives", test.ft({"tail", "json.log"}), 0,
			"levels: 1 ERROR, 1 WARN, 2 INFO\nlast ERROR (line 6)");
		test.write("logfmt.log", "msg=\"set level=error\" level=info\n"
			"level=\"error\" msg=\"boom\"\n"
			"msg=\"say \\\"level=error\\\" twice\" level=warn\n"
			"time=1 msg=\"level=error\" level=debug\n"
			"{level=error, msg=a map}\n");
		test.answers("a logfmt line counts at its own level", test.ft({"tail", "logfmt.log"}), 0,
			"levels: 2 ERROR, 1 WARN, 1 INFO\n");
	}

	void entriesOfUncountedLevels(testCase& test) {
		test.write("app.log", "level=error msg=\"job failed\"\n"
			"ValueError: bad cell\n"
			"level=error msg=\"disk full\"\n"
			"{\"level\":20,\"msg\":\"probe\"}\n"
			"ValueError: of the probe\n"
			"level=error msg=\"disk full\"\n"
			"msg=\"set \\\"x\\\"\" level=20\n"
			"ValueError: of another probe\n");
		const programAnswer answer = test.ft({"tail", "app.log"});
		test.check("an entry at a level that is not counted ends the ERROR above it",
			answer.says(" 1 ValueError") && !answer.says("2 ValueError"), answer.all());
	}

	void causesByClass(testCase& test) {
		test.write("app.log", "2026-12-08 22:18:51 ERROR upload failed\n  path: /var/www\n  size: 12\n"
			"2026-12-08 22:18:52 ERROR database down\n  path: /var/lib\nretrying\n"
			"2026-12-08 22:18:53 ERROR Timeout one\n"
			"2026-12-08 22:18:54 ERROR db down\nCaused by: java.net.TimeoutException: x\n"
			"2026-12-08 22:18:55 ERROR job failed\nTraceback (most recent call last):\n  File \"a.py\", line 1, in f\n"
			"    key: value\nsocket.timeout: timed out\n"
			"2026-12-08 22:18:56 ERROR job failed\nTypeError: x is not a function\n    at f (a.js:1:2)\n"
			"2026-12-08 22:18:57 ERROR job failed\norg.app.Conflict: twice\n");
		const programAnswer answer = test.ft({"tail", "app.log"});
		test.answers("a line below an ERROR is its cause only when it names an exception", answer, 0,
			"note: ERROR entries by root cause: 1 \"upload failed\", 1 \"database down\", 1 \"Timeout one\","
			" 1 java.net.TimeoutException, 1 socket.timeout, 1 TypeError, 1 org.app.Conflict\n");
	}

	void causesOfEntriesLeftOut(testCase& test) {
		test.write("app.log", "2026-12-08 22:18:51 ERROR upload failed\njava.io.IOException: closed\n"
			"2026-12-08 22:18:53 ERROR Timeout one\n"
			"2026-12-08 22:18:54 ERROR db down\nCaused by: java.net.TimeoutException: x\n");
		test.answers("an entry the pattern leaves out gives no cause to the one before it",
			test.ft({"tail", "--pattern", "Timeout|ERROR upload", "app.log"}), 0,
			"root cause: 1 java.io.IOException, 1 \"Timeout one\"\n");
	}

	const testGroup GROUP("data", {{"levels of PHP lines in every time zone", phpTimeZones},
		{"levels written inside a value", levelsInsideValues},
		{"entries of levels that are not counted", entriesOfUncountedLevels},
		{"root causes by class name", causesByClass}, {"root causes under a pattern", causesOfEntriesLeftOut}});
}
