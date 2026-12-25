#pragma once
#include "ftResult.h"
#include "json.h"
#include "text.h"

#include <string>

// ft_run: runs one PHP file, or PHP code, and returns its exit code and output, so a model can run the tests it just
// edited without a shell. A file or code of another language runs as ft_exec runs it, with a note that says so.
// Plain mode is php with errors displayed, in base. Hardened mode adds PHP's own sandboxing for code that is not
// trusted yet: no php.ini, no shell, socket or curl functions, no files outside base, a small memory budget.
class phpRun {
public:
	static ftResult run(const Json& arguments);
};

// ft_exec: runs one program from an allow-list, the way ft_run runs PHP: its arguments go straight to it with no
// shell, so nothing needs quoting and nothing can be injected; it runs in base, is stopped after a timeout, and its
// output is capped. It covers the programs ft has no tool of its own for. A program ft does have a tool for is
// refused with that tool's name, so a model learns the ft route instead of the shell's, unless the settings name it.
class programExec {
public:
	static ftResult run(const Json& arguments);
	// Why it does not run what the arguments name, '' when it does. Whether the program is there is not looked at, as
	// that may change.
	static std::string refusal(const Json& arguments);
	// The names of the programs it runs: its own list, then those the user's settings add.
	static Strings programs();
	// The ft tools that do what a shell's own syntax does, each after a lead; '' when none of them is served.
	static std::string shellRoutes(const std::string& lead);
	// Whether there is a program it refuses with the name of the ft tool that does its job.
	static bool sendsToOtherTools();
	// The program, '' for none, then its arguments. command may hold the whole command line, in one text or a list as
	// ft_test takes it: the words after its first go before args. Shell syntax in a text is refused.
	static Strings commandLine(const Json& arguments, const std::string& tool);
	// Whether the lists name the program, run by ft_exec or done by an ft tool.
	static bool isListed(const std::string& program);
	// The path of the first word of a command line, checked against the lists, for the tool that runs it: ft_exec, or
	// ft_job, which starts the same programs in the background. A bare name is looked up on PATH; a path is one under
	// base and runs as given. The lists judge the name alone, so they keep a session to known tools by habit, not
	// against one set on getting round them.
	static std::string located(const Strings& line, const std::string& base, const std::string& tool);
	// What a program is given for the rest of its line: the words as they are, for curl after a limit to the protocols
	// that only read, since a gopher or dict URL holds what is sent.
	static Strings argumentsOf(const Strings& line);
};

// ft_rs: hands ONE shell command, a single line, to the relay program the user's settings name and returns its output
// and exit code, so a session with no Bash tool can still run a command on a remote host. How the relay gets it
// there, over ssh or another way, is its own affair.
class remoteShell {
public:
	static ftResult run(const Json& arguments);
};
