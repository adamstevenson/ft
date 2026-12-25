// Encoded texts told by what they hold, the claims of a token, JSON kept as it is written, and dates far from now.
#include "searchChecks.h"

using searchChecks::inBase64;
using searchChecks::inBase64Url;

namespace {
	std::string tokenOf(const std::string& claims) {
		return text::trimRight(inBase64Url(R"({"alg":"HS256"})"), "=") + "." + text::trimRight(inBase64Url(claims), "=")
			+ ".sig";
	}

	void longTexts(testCase& test) {
		test.write("hex.txt", text::repeat("48656c6c6f ", 40000));
		test.answers("long hex is told", test.ft({"decode", "--file", "hex.txt"}), 0, "decoded hex");
		test.write("string.txt", "\"" + text::repeat("a\\n", 400000) + "\"");
		test.answers("a long JSON string is told", test.ft({"decode", "--file", "string.txt"}), 0, "decoded json");
		test.write("url64.txt", inBase64Url("?\?>" + text::repeat("plain words here ", 120000)));
		test.answers("long base64url is told", test.ft({"decode", "--file", "url64.txt"}), 0, "decoded base64url");
	}

	void farDates(testCase& test) {
		const programAnswer farAhead = test.ft({"time", "--at", "@99999999999999999", "Asia/Tokyo"});
		test.answers("a year past two billion", farAhead, 0, "3168875820-09-06T09:46:39Z");
		test.answers("in a zone too", farAhead, 0, "3168875820-09-06 18:46:39 JST");
		test.answers("a date that does not exist", test.ft({"time", "--at", "2026-02-30"}), 1, "there is no such date");
	}

	void claims(testCase& test) {
		test.answers("an expiry no clock reaches", test.ft({"decode", tokenOf(R"({"exp":1e30})")}), 0,
			"exp 1.0E+30: too large to be a time");
		test.answers("an expiry far ahead", test.ft({"decode", tokenOf(R"({"exp":99999999999999})")}), 0, "expires in");
		test.answers("a claim keeps its digits",
			test.ft({"decode", tokenOf(R"({"sub":12345678901234567890123,"v":1.0})")}), 0,
			"\"sub\": 12345678901234567890123,\n    \"v\": 1.0\n");
	}

	void jsonAsWritten(testCase& test) {
		test.answers("and so does decoded JSON",
			test.ft({"decode", inBase64(R"({"id":12345678901234567890123,"rate":1.50,"n":[-0.0,1E5,7]})")}), 0,
			"\"id\": 12345678901234567890123,\n    \"rate\": 1.50,\n    \"n\": [\n        -0.0,\n        1E5,\n        7\n");
		test.answers("a JSON document is its own text", test.ft({"decode", R"({"a":"one\ntwo","id":2.0})"}), 0,
			"{\n    \"a\": \"one\\ntwo\",\n    \"id\": 2.0\n}");
		test.answers("text with a backslash is no JSON string", test.ft({"decode", R"(say "no\tthing" here)"}), 2, "base64");
	}

	const testGroup GROUP("search", {{"long encoded texts", longTexts}, {"dates far from now", farDates},
		{"the claims of a token", claims}, {"JSON as it is written", jsonAsWritten}});
}
