#pragma once
#include "programAnswer.h"
#include "testCase.h"

#include <string>

// The Makefile and the scripts of ft beside sources that compile in a second: each of the five programs only writes how
// it was called into a log. The test gets a home of its own, and first on its PATH a `claude` that keeps its
// registration in that home, so nothing reaches the real one.
class toySources {
public:
	explicit toySources(testCase& test);

	// The folder of ft's real sources.
	static std::string original();

	const std::string& folder() const { return sources; }
	const std::string& home() const { return homeFolder; }
	// The folder the programs go to when nobody says where.
	std::string bin() const { return homeFolder + "/.local/bin"; }

	// "install.sh --register", run with sh from another folder.
	programAnswer run(const std::string& script, const Strings& options = {}) const;
	programAnswer make(const Strings& arguments) const;
	// Puts the real ft-hook and leanft into a folder in place of those that only log, for a test of what they take out.
	void putRealSwitches(const std::string& folder) const;

	// The names of the files in a folder, "ft ft-full".
	static std::string namesIn(const std::string& folder);
	// How the programs and claude were called since the last time, a line each.
	std::string calls() const;
	// From now on this program fails when it is called; '' for none.
	static void breakProgram(const std::string& name);
	// Claude Code has the server registered with this program.
	void registerServer(const std::string& program) const;
	// The program it is registered with, '' for none.
	std::string registered() const;

private:
	testCase& test;
	std::string sources;
	std::string homeFolder;

	void copyScripts();
	void writePrograms();
	void setEnvironment() const;
};
