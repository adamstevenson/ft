#pragma once
#include "json.h"
#include "text.h"

#include <string>

class ftCommand {
public:
	virtual ~ftCommand() = default;

	virtual std::string name() const = 0;
	virtual std::string summary() const = 0;
	virtual std::string helpText() const = 0;
	// The command's options and MCP face, one structure: argParser takes its flag lists and the help's
	// options from it, and ftSchema turns it into the ft_* tool ftmcp serves. See grepCommand::spec().
	virtual Json spec() const = 0;
	// The exit code.
	virtual int run(const Strings& arguments) = 0;
};
