#pragma once
#include "fakeServers.h"
#include "startedProgram.h"
#include "testCase.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// The world an example of a tool's spec runs in. {dir} is a folder of small files, made anew before every run, so an
// example that moves or deletes them runs the same way twice; a service starts when an example first needs it.
class conformanceFixtures {
public:
	// What stands for what in an example's arguments and stdin.
	using replacements = std::map<std::string, std::string>;

	// The test file of {dir} that ft_test runs, which takes PHP.
	static constexpr const char* PHP_TEST = "{dir}/tests/passing.php";

	explicit conformanceFixtures(testCase& test);

	// The value of every placeholder an example with these needs can use.
	replacements prepare(const Strings& needs);

private:
	testCase& test;
	// Outside of the current folder, so ft names its files by their whole paths.
	std::string root;
	std::string folder;
	std::map<std::string, replacements> services;
	std::vector<fakeServer> servers;
	std::optional<fakeDnsServer> names;
	std::optional<startedProgram> sleeper;

	void rebuildFolder();
	replacements service(const std::string& need);
	replacements started(const std::string& need);
	replacements webServer();
	replacements dnsServer();
	replacements tlsServer();
	replacements repository();
	replacements freshSleeper();
};
