#pragma once
#include "text.h"

#include <string>

// What a call of codeloop asks for.
struct loopCall {
	std::string task;
	// The project: a whole path without symlinks.
	std::string folder;
	// '' for the one Claude Code takes by itself.
	std::string model;
	std::string effort = "low";
	// The project's tests, as leanft takes them.
	std::string check;
	bool isCheckGiven = false;
	// In dollars.
	double budget = 2;
	// How often the model is asked: once for the task, then once for each time that the tests fail.
	long long turns = 4;
	// Folders outside the project.
	Strings readable;
	Strings writable;
	bool hasNetwork = false;
	bool isSandboxed = true;
	bool isDry = false;

	static std::string usage();
	// Whether one of these options is among the arguments. What stands after a -- is none.
	static bool isAsking(const Strings& arguments, const Strings& names);
	// Fails for arguments that are no such call. A task of "-" is read from stdin.
	static loopCall of(const Strings& arguments);
	// The call that the hook after an edit is started with; it has no task.
	static loopCall ofHook(const Strings& arguments);
	// What the sandbox lets in beside the project, as the options that say so to another program.
	Strings openings() const;

private:
	void take(const Strings& arguments, Strings& words);
	bool takeSwitch(const std::string& name);
	void takeValue(const std::string& name, const std::string& value);
	void settle();
};
