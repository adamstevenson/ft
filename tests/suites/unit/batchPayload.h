#pragma once
#include "answerWords.h"
#include "testCase.h"

#include <string>

// What ft batch reads on its stdin, all with one boundary.
namespace batchPayload {
	inline const std::string BOUNDARY = "@@ft-boundary-b@@";
	// The closing boundary, which a payload may leave out.
	inline const std::string END = "@@ft-boundary-b@@\n";

	// A boundary line with these words, and the lines below it.
	inline std::string section(const std::string& words) {
		return BOUNDARY + " " + words + "\n";
	}

	inline std::string section(const std::string& words, const std::string& body) {
		return section(words) + body + "\n";
	}

	inline std::string replacing(const std::string& anchor, const std::string& with) {
		return section("replace", anchor) + section("with", with);
	}

	// The same for an anchor with more words on its boundary line: "@9", "in a.php".
	inline std::string replacing(const std::string& where, const std::string& anchor, const std::string& with) {
		return section("replace " + where, anchor) + section("with", with);
	}

	inline std::string deleting(const std::string& anchor) {
		return section("delete", anchor);
	}

	struct edit {
		std::string file;
		std::string before;
		std::string payload;
		std::string after;
	};

	// One check that the batch ends with exit 0 and leaves the file with the content after it.
	inline programAnswer checkEdit(testCase& test, const std::string& label, const edit& given) {
		test.write(given.file, given.before);
		const programAnswer answer = test.ft({"batch", given.file}, {.input = given.payload});
		const std::string content = test.read(given.file);
		test.check(label, answer.exit == 0 && content == given.after, answer.all() + "now: " + content);
		return answer;
	}

	struct refusedEdit {
		std::string file;
		std::string content;
		std::string payload;
		int exit = 2;
		// In its errors, in any case.
		std::string words = "";
	};

	// One check that the batch ends with this exit code and these words, and leaves the file as it was.
	inline programAnswer checkRefusal(testCase& test, const std::string& label, const refusedEdit& given) {
		test.write(given.file, given.content);
		const programAnswer answer = test.ft({"batch", given.file}, {.input = given.payload});
		const std::string content = test.read(given.file);
		test.check(label, answer.exit == given.exit && answerWords::hasInAnyCase(answer.errors, given.words)
			&& content == given.content, answer.all() + "now: " + content);
		return answer;
	}
}
