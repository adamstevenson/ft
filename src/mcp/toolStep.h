#pragma once
#include "ftResult.h"
#include "json.h"
#include "mcpTool.h"
#include "text.h"
#include "toolParameters.h"

#include <string>

// The one call ft_each and ft_retry make again and again: {tool, ...that tool's arguments}, any tool ft_pipe runs. The
// step is checked once, before anything runs, by ft_pipe's rules (no editors, git only reads). Each call answers with
// an ftResult, which carries its exit code, and statusOf() says whether it went ok, failed or found nothing. A
// parameter the tool does not take is named once by notesOn(), and a call that failed for want of one says what the
// tool takes.
class toolStep {
public:
	enum class status { ok, failed, nothing };
	static constexpr std::size_t LINE_CLIP = 160;

	explicit toolStep(const toolTable& tools) : tools(tools) {}

	// A step as given (an object, or its JSON), with the ft_ prefix dropped from its tool; a plain list of words is an
	// exec step.
	Json checked(const std::string& label, const Json& given) const;
	// The tool a checked step names.
	const mcpTool& toolOf(const Json& step) const;
	// One call of a checked step, with base unless the step names its own; a step's filter narrows its own output, what
	// it shows and what it hands on. What a call that failed says is its body, never data for a next step.
	ftResult outcome(const Json& step, const std::string& base) const;
	// The notes a checked step's arguments earn, said once however many times it runs: other names read as the tool's
	// own, and the names it does not take, which it runs without.
	Strings notesOn(const Json& step) const;
	// What is wrong with a value of a checked step that has no {item} to fill, so that no call of it can work; '' for
	// nothing.
	std::string problemOf(const Json& step) const;
	// Why its tool would refuse a checked step however often it is called, such as a program ft_exec does not run; ''
	// for nothing.
	std::string refusalOf(const Json& step, const std::string& base) const;

	// The tools whose exit code alone says whether a call worked, since a program that prints nothing has still done its
	// job: run, exec and git.
	static bool runsProgram(const std::string& tool);
	static status statusOf(const std::string& tool, const ftResult& result);
	// "ok", "nothing", or how a failure ended: "exit 4", "KILLED after 5 seconds".
	static std::string statusWord(const std::string& tool, const ftResult& result);
	// "KILLED after 5 seconds" for a program stopped at its timeout, whose exit code reads as a death by a signal; ''
	// for any other ending.
	static std::string timeoutWords(const std::string& tool, const ftResult& result);
	// What a call printed: a program's output, any other tool's whole reply.
	static std::string outputOf(const std::string& tool, const ftResult& result);
	// A call in one line: a tool's verdict, a program's first line of output, or what its exit code means when it printed
	// nothing. That a program was stopped at its timeout is left to timeoutWords().
	static std::string wholeLine(const std::string& tool, const ftResult& result);
	// The same, cut to LINE_CLIP bytes.
	static std::string oneLine(const std::string& tool, const ftResult& result);
	// The first lines of a call's text, and how many more there were.
	static std::string excerpt(const std::string& text, std::size_t limit);
	// The same of a text that was cut, counting what is missing from the whole one.
	static std::string excerpt(const std::string& text, std::size_t limit, const std::string& whole);

private:
	toolTable tools;

	toolParameters::reading callOf(const Json& step, const mcpTool& tool) const;
	toolParameters::reading callIn(const std::string& base, const Json& step, const mcpTool& tool) const;
};
