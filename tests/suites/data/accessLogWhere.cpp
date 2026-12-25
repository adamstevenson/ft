// Several conditions on the fields of an access log in one where, and those that cannot be read.
#include "testCase.h"

namespace {
	void writeAccessLog(testCase& test) {
		const std::string start = " - - [08/Dec/2026:10:00:00 +0000] \"";
		test.write("access.log", "1.1.1.1" + start + "GET /a HTTP/1.1\" 500 100 \"-\" \"curl/8\" 0.250\n"
			"2.2.2.2" + start + "GET /b HTTP/1.1\" 200 2000 \"-\" \"curl/8\" 0.010\n"
			"3.3.3.3" + start + "POST /a HTTP/1.1\" 200 30 \"-\" \"foo bar\" 0.020\n"
			"4.4.4.4" + start + "GET /c HTTP/1.1\" 404 - \"-\" \"curl/8\" 0.030\n"
			"5.5.5.5" + start + "POST /d HTTP/1.1\" 200 1500 \"-\" \"x status=1\" 0.900\n");
	}

	programAnswer pathsWhere(const testCase& test, const std::string& condition, const std::string& flag = "--where") {
		return test.ft({"tally", "--field", "path", flag, condition, "access.log"});
	}

	void joinedInAnyWay(testCase& test) {
		writeAccessLog(test);
		const Strings oneLine = {"method=GET status=500", "status=500 method=GET", "method=GET, status=500",
			"path=/a status=500", "ip=1.1.1.1 method=GET", "status=500, method=GET path=/a", "method=GET bytes=100"};
		for(const std::string& condition : oneLine) {
			test.answers("the one line where " + condition, pathsWhere(test, condition), 0,
				"1 value of path from 1 of 5 access-log lines");
		}
		test.answers("where_not drops that line alone", pathsWhere(test, "method=GET status=500", "--where-not"), 0,
			"4 values of path from 4 of 5");
		test.answers("a value may hold a blank", pathsWhere(test, "agent=foo bar"), 0, "1 value of path from 1 of 5");
		test.answers("and in quotes another condition", pathsWhere(test, "agent=\"x status=1\" status=200"), 0,
			"1 value of path from 1 of 5");
		test.answers("a condition beside words that are none is refused", pathsWhere(test, "method=GET status=500 now"),
			1, "cannot read 'method=GET status=500 now' as conditions on access-log fields");
	}

	void valuesWithACommaInThem(testCase& test) {
		const std::string start = "1.1.1.1 - - [08/Dec/2026:10:00:00 +0000] \"GET ";
		test.write("access.log", start + "/a,b HTTP/1.1\" 500 100 \"-\" \"curl/8\"\n"
			+ start + "/a HTTP/1.1\" 500 100 \"-\" \"curl/8\"\n");
		for(const char* condition : {"path=/a,b", "status>=500 path=/a,b", "path=/a,b status=500",
			"path=/a,b,status>=500", "path=/a,b, status=500", "path=/a,b && status=500", "path=/a,b and status=500",
			"status=500,path=/a,b", "status=500 path=/a,b,bytes>=100", "path=\"/a,b\",status=500", "path=/a,b,",
			"bytes<1,000,path=/a,b,status=500"}) {
			test.answers("a comma in the value of " + std::string(condition), pathsWhere(test, condition), 0,
				"1 value of path from 1 of 2 access-log lines");
		}
		test.write("access.log", start + "/a,,b HTTP/1.1\" 200 100 \"-\" \"curl/8\"\n"
			+ start + "/a,b HTTP/1.1\" 200 100 \"-\" \"curl/8\"\n");
		test.answers("two commas stay two", pathsWhere(test, "path=/a,,b,status=200"), 0, "1  /a,,b");
		test.answers("a condition that cannot be read is not taken for more of the value",
			pathsWhere(test, "path=/a,b,status~2"), 1, "cannot read 'path=/a,b,status~2'");
	}

	void numbersAsWritten(testCase& test) {
		writeAccessLog(test);
		for(const char* condition : {"bytes>1k", "bytes>1,000", "bytes>1000", "bytes>1,000 status=200",
			"status=200, bytes>1,000, bytes<1M"}) {
			test.answers("a number may be written as in " + std::string(condition), pathsWhere(test, condition), 0,
				"2 values of path from 2 of 5");
		}
		test.answers("where_not reads it so too", pathsWhere(test, "bytes>1k", "--where-not"), 0,
			"3 values of path from 3 of 5");
		test.answers("and stats", test.ft({"stats", "--field", "bytes", "--where", "bytes>1k", "access.log"}), 0,
			"sum     3500");
	}

	void refused(testCase& test) {
		writeAccessLog(test);
		for(const char* condition :
			{"duration>=100ms", "status=200,500", "method>GET", "path~/a", "status = 200 path = /a"}) {
			test.answers("not read: " + std::string(condition), pathsWhere(test, condition), 1,
				"cannot read '" + std::string(condition) + "' as conditions on access-log fields");
			test.answers("nor by stats: " + std::string(condition),
				test.ft({"stats", "--field", "bytes", "--where", condition, "access.log"}), 1, "status>=500");
		}
		for(const char* condition : {"status=200 or status=500", "status=200 || status=500"}) {
			test.answers("where_not does not take either of two: " + std::string(condition),
				pathsWhere(test, condition, "--where-not"), 1, "asks for either condition");
		}
		test.answers("a PCRE stays one", pathsWhere(test, "path=/a(b|c)"), 2, "(where /path=/a(b|c)/)");
		test.answers("and brackets make one of a text that starts as a condition", pathsWhere(test, "(status=1)"), 0,
			"1 value of path from 1 of 5");
		test.answers("and so does any other text", pathsWhere(test, "curl"), 0, "3 values of path from 3 of 5");
	}

	// Without a field the lines need not be those of an access log, so the text is matched, and said to be.
	void withoutAField(testCase& test) {
		test.write("app.log", "status=200 or status=500\nstatus=404\n");
		test.answers("a condition that cannot be read is matched as a PCRE",
			test.ft({"tally", "--where", "status=200 or status=500", "app.log"}), 0,
			"1 value from 1 of 2 lines (where /status=200 or status=500/, matched as a PCRE)");
	}

	const testGroup GROUP("data", {{"conditions on a log joined in any way", joinedInAnyWay},
		{"values with a comma in them", valuesWithACommaInThem},
		{"numbers in the conditions on a log", numbersAsWritten}, {"conditions on a log that cannot be read", refused},
		{"conditions on a log without a field", withoutAField}});
}
