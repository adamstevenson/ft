#pragma once
#include "json.h"
#include "text.h"

#include <optional>
#include <string>
#include <string_view>

// Where make put the programs under test.
namespace builtPrograms {
	void setFolder(const std::string& folder);
	const std::string& folder();
	// path("ft-mcp") is the server.
	std::string path(const std::string& name);
}

struct programOptions {
	std::string input = "";
	// '' for the current one.
	std::string folder = "";
	// In place of this process's; testEnvironment::with() gives one with changes.
	std::optional<Strings> environment = std::nullopt;
	// The shell's ulimit -v and -d; 0 for none.
	long long addressSpaceKilobytes = 0;
	long long dataKilobytes = 0;
	// The shell's ulimit -t, for work that once took too long: the seconds of a processor after which it is ended,
	// which other work on the machine does not use up; 0 for none.
	long long processorLimit = 0;
	// Seconds after which it is killed.
	double timeout = 120;
};

// What a program that ran to its end printed.
struct programAnswer {
	// 128 plus the signal that ended it, if one did.
	int exit = -1;
	std::string output;
	std::string errors;
	double seconds = 0;
	// What it and the programs it started took of the processors, which other work on the machine hardly changes.
	double processorSeconds = 0;

	static programAnswer of(const Strings& command, const programOptions& options = {});
	// A command line for /bin/sh.
	static programAnswer ofShell(const std::string& line, const programOptions& options = {});

	// The output, then the errors.
	std::string all() const { return output + errors; }
	bool says(std::string_view words) const { return text::contains(output, words); }
	bool complains(std::string_view words) const { return text::contains(errors, words); }
	// The first line of the output, and what comes below it.
	std::string verdict() const;
	std::string rows() const;
	// The lines of all(), without the empty one after the last line end.
	Strings lines() const;
	// The lines that start with "note: ", without that.
	Strings notes() const;
	// The output as JSON; null when it is none.
	Json json() const;
};
