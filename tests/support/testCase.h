#pragma once
#include "json.h"
#include "programAnswer.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

// One test: what its checks found, and a folder of its own. Every test runs in a process of its own, with that folder
// as its current one, so it may change the environment, the folder and the umask without a thought for the others. Its
// temporary folder (TMPDIR), ft's state (XDG_STATE_HOME) and ft's settings (XDG_CONFIG_HOME, with no FT_CONFIG) are its
// own too, and all of it goes when it ends.
class testCase {
public:
	// The root is an empty folder; a line of JSON goes into the results file for each check that fails.
	testCase(const std::string& root, const std::string& resultsPath);

	// A check states what holds. The detail, shown when it does not, is best what the program answered.
	void check(const std::string& label, bool holds, const std::string& detail = "");
	// The two are equal, in type as well.
	void same(const std::string& label, const Json& answer, const Json& expected);
	// The program ended with this exit code and its output or its errors hold the words.
	void answers(const std::string& label, const programAnswer& answer, int exit, std::string_view words);
	// The program took fewer seconds of the processors than this.
	void inTime(const std::string& label, const programAnswer& answer, double seconds);
	// Gives up on the rest of the test, as a failure.
	[[noreturn]] void stop(const std::string& reason);

	// The current folder: no trailing slash, no symlink in its path.
	const std::string& folder() const { return ownFolder; }
	// Another empty folder, outside of folder().
	std::string newFolder();
	// The path of a name in folder(); an absolute path stays as it is. The calls below take either.
	std::string pathOf(const std::string& name) const;
	// The folders above the file are made too. Files written so replace one that is there.
	void write(const std::string& name, std::string_view content, mode_t mode = 0);
	void append(const std::string& name, std::string_view content);
	void makeFolder(const std::string& name, mode_t mode = 0755);
	void makeLink(const std::string& target, const std::string& name);
	void makePipe(const std::string& name, mode_t mode = 0600);
	void setTime(const std::string& name, long long epoch);
	// '' for a file that cannot be read.
	std::string read(const std::string& name) const;

	// ft, run in the current folder.
	programAnswer ft(const Strings& arguments, const programOptions& options = {}) const;

	// Called by the runner once the test has returned.
	void reportPassed() const;

private:
	std::string root;
	std::string resultsPath;
	std::string ownFolder;
	int foldersMade = 0;
	long long passed = 0;

	void require(bool isDone, const std::string& doing);
};

enum class company {
	// Runs at the same time as others.
	any,
	// Runs with no other test beside it, as it measures time or memory or looks at the whole machine.
	none,
};

struct listedTest {
	std::string name;
	std::function<void(testCase&)> work;
	company beside = company::any;
};

// The tests of a suite that one file holds, which add themselves to the list when the program starts:
//   const testGroup GROUP("files", {{"copied permissions", copiedPermissions}, {"moves", moves}});
class testGroup {
public:
	struct member {
		std::string suite;
		listedTest test;
	};

	testGroup(const std::string& suite, const std::vector<listedTest>& tests);
	// Every test of every group.
	static const std::vector<member>& all();
};
