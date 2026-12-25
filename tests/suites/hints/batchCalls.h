#pragma once
#include "testCase.h"

#include <map>
#include <string>

// Calls of ft batch on small files, and what it said of them.
namespace batchCalls {
	// One edit of a file that holds this content: the notes on it that hold these words.
	Strings replaceNotes(testCase& test, const std::string& content, const std::string& anchor,
		const std::string& replacement, const std::string& words);

	// What ft batch --json answered.
	struct report {
		Json json;
		// What the first of the files edited holds after it.
		std::string content;

		// The report on a file that was written, null for one that was not.
		const Json& written(std::size_t file = 0) const { return json["written"].at(file); }
		// The first thing to check in it, '' for none.
		std::string check(std::size_t file = 0) const { return written(file)["check"].at(0).text(); }
		bool hasCheck(std::size_t file = 0) const { return written(file).has("check"); }
		// Why the first file that was refused was.
		std::string refusal() const { return json["failed"].at(0)["reason"].text(); }
		std::string text() const { return json.plain(); }
	};

	using namedFiles = std::map<std::string, std::string>;

	// A payload is written with @@ alone for each marker. The files are put in a new folder, which the paths in the
	// report are relative to.
	report ofFolder(testCase& test, const namedFiles& files, const Strings& edited, const std::string& payload,
		const Strings& flags = {});
	report ofFile(testCase& test, const std::string& content, const std::string& payload, const Strings& flags = {});
}
