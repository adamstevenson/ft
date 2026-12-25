#pragma once
#include "ftCommand.h"
#include "text.h"

#include <string>

// The command line: picks the command, runs it and prints what it says.
class ftApp {
public:
	// The arguments less the program's name. The exit code.
	static int main(const Strings& arguments);
	// What main() was given, for the program that takes a call over (fullProgram.h).
	static const Strings& given();

	// In the order ft help lists them.
	static Strings commandNames();
	// nullptr for a name no command has.
	static ftCommand* commandNamed(const std::string& name);
};
