#include "programTools.h"

#include "cappedRun.h"
#include "fail.h"
#include "files.h"
#include "givenPath.h"
#include "givenValue.h"
#include "phpSandbox.h"
#include "programRuns.h"
#include "regex.h"
#include "runRoutes.h"
#include "stepInput.h"
#include "toolMentions.h"

namespace {
	// A call of one of PHP's program starters by its plain name. The lookbehind passes over a method (->exec),
	// a static call (::exec), a variable function ($exec), a longer name (myexec) and a namespaced one (\Db\exec); the
	// part before the | passes over a declaration (function exec, function &exec) and a class (new exec).
	const std::string STARTS_PROGRAMS = R"re(~(?<![\w$])(?i:function\s*&\s*|function\s+|new\s+)\w+\s*\((*SKIP)(*FAIL))re"
		R"re(|(?<![\w$>:\\])(exec|shell_exec|system|passthru|proc_open|popen)\s*\(~)re";

	// The seconds PHP gets past its own timer to end by it.
	constexpr long long PHP_GRACE = 2;

	struct phpScript {
		// The php arguments naming what runs.
		Strings arguments;
		// The PHP itself.
		std::string source;
	};

	// The -- ends php's own options, so the script's arguments reach $argv even when they start with a dash.
	phpScript inlineScript(const std::string& code, const std::string& base) {
		const std::string problem = runRoutes::commandLineProblem(code, base);
		if(!problem.empty()) fail(problem);
		return {{"-r", runRoutes::withoutOpenTag(code), "--"}, code};
	}

	phpScript fileScript(const std::string& given, const std::string& base) {
		if(given.empty()) fail("ft_run: give file, a .php file to run, or code, inline PHP");
		const std::string file = givenPath::under(base, given);
		const std::string real = files::resolved(file).value_or("");
		if(!files::isFile(real)) fail("ft_run: no such file: " + file);
		if(!text::endsWith(real, ".php")) fail("ft_run: only .php files can be run");
		return {{real}, files::read(real).value_or("")};
	}

	phpScript scriptIn(const Json& arguments, const std::string& base) {
		const std::string code = givenValue::text(arguments, "code");
		if(!code.empty()) return inlineScript(code, base);
		return fileScript(givenValue::text(arguments, "file"), base);
	}

	// The command that runs a file or code of another language, none for PHP.
	Strings otherCommand(const Json& arguments) {
		const std::string code = givenValue::text(arguments, "code");
		const std::string file = givenValue::text(arguments, "file");
		if(!code.empty() && !file.empty()) fail("ft_run: give file or code, not both");
		if(!code.empty()) return runRoutes::forCode(code);
		return runRoutes::forFile(file);
	}

	ftResult asExecRun(const Json& arguments, const Strings& command) {
		if(toolMentions::isHidden("exec")) fail("ft_run: " + command[0] + " runs this, and only PHP is run here");
		if(arguments["hardened"].truthy()) {
			fail("ft_run: hardened sandboxes PHP alone, and " + command[0] + " runs this, so nothing ran; ft_exec runs it "
				"with no sandbox");
		}
		Json call = arguments;
		for(const char* own : {"file", "code", "hardened"}) call.fields().erase(own);
		call["command"] = command;
		ftResult result = programExec::run(call);
		Strings line = command;
		givenValue::append(line, givenValue::texts(arguments, "args"));
		result.notes.push_back(runRoutes::note(line));
		return result;
	}

	// PHP's own timer fires first with a readable fatal; the kill is the backstop for time spent outside PHP.
	Strings options(const std::string& folder, long long timeout, bool isHardened) {
		if(isHardened) return phpSandbox::options(folder, timeout);
		return {"-d", "display_errors=1", "-d", "max_execution_time=" + std::to_string(timeout)};
	}

	// The note for a script that starts programs itself, '' for any other: a loop over exec or proc_open stands in
	// for ft_each and ft_retry, and the statuses it reports are only as right as the loop.
	std::string ownRunnerNote(const std::string& source) {
		Strings starters;
		for(const regex::match& found : regex::all(STARTS_PROGRAMS, source)) starters.push_back(found[1]);
		if(starters.empty()) return "";
		const std::string runners = toolMentions::advice(": ", "; ",
			{"ft_each runs one step per item and answers each item's exit status and output "
				"(step={tool:\"run\", file:\"bin/x.php\", args:[\"{item}\"]}, files=[\"inputs/*\"])",
			"ft_retry reruns one step until it works"});
		return "this script starts programs itself (" + text::join(", ", givenValue::distinct(starters)) + ")" + runners
			+ "; statuses read through a runner written by hand are only as right as the runner";
	}
}

ftResult phpRun::run(const Json& arguments) {
	const Strings other = otherCommand(arguments);
	if(!other.empty()) return asExecRun(arguments, other);
	const std::string base = givenValue::base(arguments);
	if(!text::startsWith(base, "/")) fail("ft_run: base is required, the absolute directory it runs in");
	const phpScript script = scriptIn(arguments, base);
	if(!files::isFolder(base)) fail("ft_run: no such directory: " + base);
	const long long timeout = cappedRun::timeoutIn(arguments);
	const bool isHardened = arguments["hardened"].truthy();
	if(isHardened) {
		const std::string problem = phpSandbox::problemWith(base);
		if(!problem.empty()) fail("ft_run: " + problem + ", so nothing ran");
	}

	Strings command = {cappedRun::onPath("ft_run", "php")};
	givenValue::append(command, options(base, timeout, isHardened));
	givenValue::append(command, script.arguments);
	const Strings given = givenValue::texts(arguments, "args");
	givenValue::append(command, given);

	const cappedRun::capture capture = cappedRun::of({.tool = "ft_run", .command = command, .folder = base,
		.timeout = timeout + PHP_GRACE, .input = stepInput::textOf(arguments)});
	ftResult result = cappedRun::result(cappedRun::statusLine(capture, timeout), capture);
	const std::string file = givenValue::text(arguments, "file");
	if(!file.empty()) {
		Strings named = {file};
		givenValue::append(named, given);
		programRuns::number(result, {.program = script.arguments[0], .words = named}, arguments);
	}
	const std::string note = ownRunnerNote(script.source);
	if(!note.empty()) result.notes.push_back(note);
	return result;
}
