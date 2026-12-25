// ft_run: its exit line and time limit, the output it caps, and stderr beside stdout and in a pipe.
#include "mcpCalls.h"
#include "regex.h"
#include "wallClock.h"

#include <sys/resource.h>

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;

	const std::string HELLO = "<?php\necho 'hello ' . ($argv[1] ?? 'none') . \"\\n\";\nexit(3);\n";

	void plainRuns(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("hello.php", HELLO);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_run", {{"file", "hello.php"}, {"args", Json::list({"there"})}});
		test.check("ft_run runs a file with args and reports the exit code",
			!run.isError && text::startsWith(run.text, "exit 3") && run.says("hello there"), run.text);
		run = tools.call("ft_run", {{"file", "missing.php"}});
		test.check("ft_run refuses a missing file", run.isError && run.says("no such file"), run.text);
		// A stdio client waits as long as a call takes, so the requested timeout stands.
		run = tools.call("ft_run", {{"file", "hello.php"}});
		test.check("ft_run defaults to a 300s timeout", run.says("timeout 300s)"), run.text);
		run = tools.call("ft_run", {{"file", "hello.php"}, {"timeout", 100}});
		test.check("ft_run keeps the timeout asked for", run.says("timeout 100s)"), run.text);
	}

	void busyLoop(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("loop.php", "<?php\nwhile(true){}\n");
		const mcpClient::reply run = basedTools(test).call("ft_run", {{"file", "loop.php"}, {"timeout", 1}});
		test.check("ft_run stops a busy loop at the timeout",
			!run.isError && (run.says("KILLED") || run.says("Maximum execution time")), run.text);
	}

	void hardenedRuns(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("escape.php", "<?php\nvar_dump(function_exists('shell_exec'));\n"
			"var_dump(@file_get_contents('/etc/hostname') !== false);\n");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_run", {{"file", "escape.php"}, {"hardened", true}});
		test.check("ft_run hardened blocks the shell and reads outside base",
			text::countOf(run.text, "bool(false)") == 2, run.text);
		run = tools.call("ft_run", {{"file", "escape.php"}});
		test.check("ft_run plain leaves php alone", text::countOf(run.text, "bool(true)") == 2, run.text);
	}

	void writeNumbered(testCase& test) {
		test.write("numbered.php", "<?php\nfor($i = 1; $i <= 5000; $i++) echo \"row $i\\n\";\n"
			"fwrite(STDERR, \"a warning\\n\");\n");
	}

	void longOutputShown(testCase& test) {
		if(process::find("php").empty()) return;
		writeNumbered(test);
		test.write("noisy.php", "<?php\nfor($i = 0; $i < 5000; $i++) echo str_repeat('x', 100), \"\\n\";\n");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_run", {{"file", "noisy.php"}});
		test.check("ft_run caps the output", run.text.size() < 25000 && run.says("truncated"),
			std::to_string(run.text.size()));
		run = tools.call("ft_run", {{"file", "numbered.php"}, {"filter", "4999|warning"}});
		test.check("and so does one on the call itself",
			!run.isError && run.says("\nrow 4999\n") && run.says("\na warning\n") && !run.says("truncated"), run.text);
		run = tools.call("ft_run", {{"file", "numbered.php"}});
		test.check("the note on what a reply cuts says who still reads it",
			run.says("more bytes of stdout were cut; a filter on this call, or a next ft_pipe step, reads them too"),
			text::part(run.text, -300));
	}

	void longOutputRead(testCase& test) {
		if(process::find("php").empty()) return;
		writeNumbered(test);
		const basedTools tools(test);
		const Json numbered = step("run", {{"file", "numbered.php"}});
		mcpClient::reply run = tools.pipe({numbered, step("tally", {{"pipe", "text"}, {"pattern", "^(row)"}})});
		test.check("a step reads all a program wrote, not the part a reply shows",
			!run.isError && run.says("5000 values from 5000 lines") && !run.says("truncated"), run.text);
		run = tools.pipe({numbered.with(Json::object({{"as", "rows"}})), step("show", {{"from", "rows"}, {"last", 1}})});
		test.check("so does one that reads it by name",
			!run.isError && run.says("5000:row 5000") && !run.says("truncated"), run.text);
		run = tools.pipe({numbered.with(Json::object({{"filter", "4999|warning"}}))});
		test.check("a filter on such a step sifts all of it",
			!run.isError && run.says("\nrow 4999\n") && run.says("\na warning") && !run.says("truncated"), run.text);
		run = tools.call("ft_retry", {{"step", numbered}, {"until_pattern", "row 5000"}, {"attempts", 1}});
		test.check("until_pattern looks at all a program wrote",
			text::startsWith(run.text, "succeeded on attempt 1"), text::part(run.text, 0, 300));
	}

	// A stdio server starts in the session's directory, so a relative path with no base resolves there. The file is made
	// older, as one just written gets a note of its own.
	void withoutBase(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("hello.php", HELLO);
		test.setTime("hello.php", wallClock::now() - 60);
		const Json file = Json::object({{"file", "hello.php"}});
		const mcpSuite::session session = mcpSuite::stdioSession({mcpSuite::callLine(1, "ft_show", file),
			mcpSuite::callLine(2, "ft_run", file)}, test.folder());
		const std::string replies = text::join("\n", session.lines);
		test.check("stdio resolves a relative path with no base against the session directory",
			text::contains(replies, "\"text\":\"hello.php: lines 1-") && text::contains(replies, "hello none")
			&& !text::contains(replies, "is relative"), replies);
	}

	// The crash of a program would write all its memory to a file, which takes up to half a minute on a busy disk.
	void leaveNoCoreFile() {
		const struct rlimit none = {0, 0};
		::setrlimit(RLIMIT_CORE, &none);
	}

	void endings(testCase& test) {
		if(process::find("php").empty()) return;
		leaveNoCoreFile();
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_run", {{"code", "posix_kill(getmypid(), 9); sleep(5);"}});
		test.check("ft_run names a SIGKILL death", !run.isError
			&& text::startsWith(run.text, "exit 137, killed by SIGKILL, often out of memory or ft_kill ("), run.text);
		run = tools.call("ft_run", {{"code", "posix_kill(getmypid(), 15); sleep(5);"}});
		test.check("ft_run names a SIGTERM death", text::startsWith(run.text, "exit 143, killed by SIGTERM ("), run.text);
		run = tools.call("ft_run", {{"code", "posix_kill(getmypid(), 11); sleep(5);"}});
		test.check("ft_run names a SIGSEGV death",
			text::startsWith(run.text, "exit 139, killed by SIGSEGV, a segmentation fault ("), run.text);
		run = tools.call("ft_run", {{"code", "exit(124);"}});
		test.check("ft_run reads 124 as a timeout(1) timeout",
			text::startsWith(run.text, "exit 124, timed out (the timeout(1) code) ("), run.text);
		run = tools.call("ft_run", {{"code", "exit(126);"}});
		test.check("ft_run reads 126 as not started",
			text::startsWith(run.text, "exit 126, found but could not be started ("), run.text);
		run = tools.call("ft_run", {{"code", "exit(127);"}});
		test.check("ft_run reads 127 as not found", text::startsWith(run.text, "exit 127, command not found ("), run.text);
		run = tools.call("ft_run", {{"code", "exit(3);"}});
		test.check("ft_run leaves a plain exit code as it was", text::startsWith(run.text, "exit 3 ("), run.text);
	}

	void failureOfExec(testCase& test) {
		const mcpClient::reply run = basedTools(test).call("ft_exec",
			{{"command", "date"}, {"args", Json::list({"--no-such-flag"})}});
		test.check("ft_exec keeps its status line for an ordinary failure",
			!run.isError && text::startsWith(run.text, "exit 1 ("), run.text);
	}

	// A program's stderr is labelled, and never flows down a pipe.
	void errorsLabelled(testCase& test) {
		if(process::find("php").empty()) return;
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_run",
			{{"code", R"(echo "out 1\nout 2\n"; fwrite(STDERR, "err 1\nerr 2\nerr 3\n");)"}});
		test.check("ft_run shows stdout, then stderr under its own count",
			run.says("out 1\nout 2\nstderr (3 lines):\nerr 1\nerr 2\nerr 3"), run.text);
		run = tools.call("ft_run", {{"code", R"(fwrite(STDERR, "only err\n");)"}});
		test.check("ft_run with stderr alone shows it unlabelled", run.says("only err") && !run.says("stderr ("), run.text);
	}

	const Json THREE_LINES = step("run", {{"code", R"(echo "a\nb\nc\n";)"}});
	const Json PASS_ON_WITH_ERROR = step("run", {{"pipe", "text"},
		{"code", R"(echo stream_get_contents(STDIN); fwrite(STDERR, "warning: b failed\n"); exit(5);)"}});
	const Json COUNT_LINES = step("run", {{"pipe", "text"},
		{"code", R"(echo "lines=" . count(file("php://stdin")) . "\n";)"}});

	bool hasExitLine(const mcpClient::reply& run, int step, int exit) {
		return regex::matches(
			"~^steps\\[" + std::to_string(step) + "\\] \\(run\\): exit " + std::to_string(exit) + " ~m", run.text);
	}

	bool endsWithExits(const mcpClient::reply& run) {
		return regex::matches("~^exits: 0,5,0$~m", run.text);
	}

	void errorsOfSteps(testCase& test) {
		if(process::find("php").empty()) return;
		const mcpClient::reply run = basedTools(test).pipe({THREE_LINES, PASS_ON_WITH_ERROR, COUNT_LINES});
		test.check("ft_pipe shows every run step's exit, the last one too",
			hasExitLine(run, 0, 0) && hasExitLine(run, 1, 5) && hasExitLine(run, 2, 0), run.text);
		test.check("ft_pipe of run steps ends with every exit status", endsWithExits(run), run.text);
		test.check("ft_pipe hands on stdout only", run.says("lines=3"), run.text);
		test.check("ft_pipe shows a feeding step's stderr under that step", run.says("steps[1] (run): exit 5")
			&& regex::matches("~exit 5 [^\\n]*\\nstderr \\(1 line\\):\\nwarning: b failed~", run.text), run.text);
	}

	Json savedAs(const Json& step, const std::string& name) {
		return step.with(Json::object({{"as", name}}));
	}

	void errorsOfSavedSteps(testCase& test) {
		if(process::find("php").empty()) return;
		const basedTools tools(test);
		const Json first = savedAs(THREE_LINES, "first");
		const Json second = savedAs(PASS_ON_WITH_ERROR, "second");
		const Json third = savedAs(COUNT_LINES, "third");
		mcpClient::reply run = tools.pipe({first, second, third});
		test.check("ft_pipe shows the exit of steps saved with as",
			hasExitLine(run, 1, 5) && hasExitLine(run, 2, 0) && endsWithExits(run), run.text);
		test.check("a saved last step no step reads shows its text", run.says("lines=3") && !run.says("saved as"), run.text);
		run = tools.pipe({first, second, third, step("show", {{"from", "third"}, {"pipe", "text"}})});
		test.check("a saved step hands on stdout only", run.says("lines=3") && !run.says("lines=4"), run.text);
	}

	const testGroup GROUP("mcp", {{"ft_run", plainRuns}, {"ft_run of a busy loop", busyLoop},
		{"ft_run hardened", hardenedRuns}, {"long output shown", longOutputShown},
		{"long output read by a step", longOutputRead},
		{"ft_run without a base", withoutBase}, {"how a program ended", endings}, {"an ordinary failure", failureOfExec},
		{"stderr labelled", errorsLabelled}, {"stderr of a pipe's steps", errorsOfSteps},
		{"stderr of saved steps", errorsOfSavedSteps}});
}
