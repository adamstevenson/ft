#pragma once
#include "startedProgram.h"
#include "testArchives.h"
#include "testCase.h"

#include <string>
#include <utility>
#include <vector>

// What several files of the edit suite share.
namespace editChecks {
	// The commands of a batch, each with its text: {{"replace", "old"}, {"with", "new"}, {"delete L5", ""}}.
	using sections = std::vector<std::pair<std::string, std::string>>;
	std::string batchOf(const sections& commands);

	// ft batch over a file of this content, and the content afterwards; what ft said when it refused.
	programAnswer runBatch(testCase& test, const std::string& content, const sections& commands);
	std::string batched(testCase& test, const std::string& content, const sections& commands);
	// The same for a replace or rereplace with these arguments.
	programAnswer runReplace(testCase& test, const std::string& content, const Strings& arguments);
	std::string replaced(testCase& test, const std::string& content, const Strings& arguments);

	// "1\n2\n3\n" for 1 to 3.
	std::string numberedLines(int first, int last);
	// The permissions of a file in octal: "644".
	std::string modeOf(const testCase& test, const std::string& name);
	void makeHardLink(testCase& test, const std::string& from, const std::string& to);

	testArchives::tarMember file(const std::string& name, const std::string& content, mode_t mode = 0755);
	testArchives::tarMember folder(const std::string& name, mode_t mode = 0755);
	testArchives::tarMember softLink(const std::string& name, const std::string& target);
	testArchives::tarMember hardLink(const std::string& name, const std::string& target, mode_t mode = 0755);
	void writeTar(testCase& test, const std::string& name, const std::vector<testArchives::tarMember>& members);
	programAnswer extract(testCase& test, const std::string& archive, const std::string& to);

	// The id of a new snapshot of these paths.
	std::string saved(testCase& test, const Strings& paths);
	programAnswer restore(testCase& test, const std::string& id);

	// ft started with this on its stdin, which stays open; it has read it and waits for more.
	startedProgram waitingForMore(const Strings& arguments, const std::string& input);
}
