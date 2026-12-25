#pragma once
#include "text.h"

#include <string>

// A project's own tests, run in the folder a session works in. They are a file in that folder or a command line. A PHP
// file runs in PHP's own sandbox of the folder; anything else runs as the user would run it, unless the sandbox of the
// kernel is asked for.
class projectCheck {
public:
	static constexpr const char* DEFAULT = "tests.php";
	// How long any check may take, in seconds. A PHP file has PHP_SECONDS.
	static constexpr long long MOST_SECONDS = 120;
	static constexpr long long PHP_SECONDS = 12;

	enum class rights { ITS_OWN, CONFINED };

	struct outcome {
		bool hasPassed = false;
		// "tests.php: exit 1 (0.12s)", then what there is to read of a failure. What passed is left out, since the model
		// would pay for it after every edit.
		std::string text;
	};

	projectCheck(const std::string& folder, const std::string& given, rights allowed = rights::ITS_OWN);

	// Whether it is a file that runs in PHP's sandbox, by its name alone.
	static bool isPhp(const std::string& given);

	// False when the folder has no such file, and it is no command either.
	bool exists() const { return !script.empty() || !line.empty(); }
	// Why it cannot run although it is there, '' when it can.
	std::string obstacle() const;
	// The first program of a command line when the shell does not find it, '' when it does or only running can tell.
	std::string missingProgram() const;
	// Fails for one that does not exist.
	outcome run() const;

private:
	std::string folder;
	std::string given;
	rights allowed;
	// One of the two: the PHP file, or what the shell is given.
	std::string script;
	std::string line;
	// The file in the folder that the line runs, '' when it is a command.
	std::string program;

	Strings command() const;
	Strings phpCommand() const;
	// The variables a PHP file is given in place of the user's.
	Strings phpEnvironment() const;
};
