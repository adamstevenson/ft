#pragma once
#include "claudeCommand.h"
#include "codingLoop.h"
#include "loopCall.h"
#include "text.h"

// The program: gives Claude Code a task, holds it to the project's tests, and leaves nothing behind but the changes and
// a transcript.
class codeloopCommand {
public:
	// Both take the arguments after the program's name and answer with the exit code.
	static int run(const Strings& arguments);
	// What Claude Code runs after an edit: the tests, in the same sandbox as the tools.
	static int runHook(const Strings& arguments);

private:
	const loopCall call;
	const claudeCommand claude;

	explicit codeloopCommand(const loopCall& call) : call(call), claude(call) {}
	void show() const;
	// Fails when ft-mcp does not start, or has no sandbox to offer, before a model has cost anything.
	void requireTools(const std::string& temporary) const;
	int work() const;
	codingLoop::verdict workIn(const std::string& temporary, ownTests& tests, transcript& log) const;
	int conclude(const codingLoop::verdict& verdict, const std::string& transcriptPath) const;
};
