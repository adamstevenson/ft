// Which texts have the shape of a key, and how far the value of a setting goes.
#include "searchChecks.h"

namespace {
	// In parts, so that no scanner of this repository takes them for secrets.
	const std::string OPENING = std::string("s") + "k-";

	void isFound(testCase& test, const std::string& line, const std::string& words) {
		test.write("line.txt", line + "\n");
		test.answers("found: " + line, test.ft({"secrets", "line.txt"}), 0, words);
	}

	void isNoSecret(testCase& test, const std::string& line) {
		test.write("line.txt", line + "\n");
		test.answers("not taken for a secret: " + line, test.ft({"secrets", "line.txt"}), 2, "no secrets found");
	}

	void openAiKeys(testCase& test) {
		isFound(test, "x " + OPENING + "or-v1-" + text::repeat("0a1b", 16), "OpenAI key");
		isFound(test, "x " + OPENING + "proj-Ab_9-" + text::repeat("Zq8w", 6) + "-x", "OpenAI key");
		isNoSecret(test, "<label class=\"" + OPENING + "toggleable__label " + OPENING
			+ "toggleable__label-arrow\">LinearRegression</label>");
		isNoSecret(test, "<div class=\"" + OPENING + "estimator-container-wrapper-large-2\">");
		isNoSecret(test, "id " + OPENING + "550e8400-e29b-41d4-a716-446655440000");
		test.write("classes.html", text::repeat(OPENING + "ab-", 150000) + "\n");
		searchChecks::answersWithin(test, "a long run of what starts a key", 10, {"secrets", "classes.html"},
			"no secrets found");
	}

	void valuesWithCommas(testCase& test) {
		isFound(test, "db.password=S3cret,Pass!x99", "password assignment  S3cr… (15 chars)");
		isFound(test, "export DB_PASSWORD=S3;cr3t,x99,", "password assignment  S3;c… (11 chars)");
		isFound(test, "  password: S3cret,Pass!x99\r", "(15 chars)");
		isFound(test, "password=S3cretPass;user=sa;x=1", "(10 chars)");
	}

	void longValues(testCase& test) {
		test.write("long.txt", "password=S3cret" + text::repeat(",.a.", 1000000) + "\n");
		searchChecks::answersWithin(test, "a value with a million commas", 10, {"secrets", "long.txt"},
			"(4000006 chars)");
		test.write("names.txt", text::repeat("password=", 100000) + "\n");
		searchChecks::answersWithin(test, "a line of many names", 10, {"secrets", "names.txt"}, "secret");
	}

	void valuesThatEndAtThem(testCase& test) {
		isNoSecret(test, "password=S3cret;user=administrator");
		isNoSecret(test, "{password:S3cret,user:administrator}");
		isNoSecret(test, "call(token=ab1,Cd2,Ef3)");
		isNoSecret(test, "password=S3cret, and more of it");
	}

	const testGroup GROUP("search", {{"keys of OpenAI", openAiKeys}, {"values with commas", valuesWithCommas},
		{"long values", longValues}, {"values that end at commas", valuesThatEndAtThem}});
}
