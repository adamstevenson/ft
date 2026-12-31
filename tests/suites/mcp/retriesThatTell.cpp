// What ft_retry takes for a match of until_pattern, and what it says of the output, the losses and the timeout of the
// last attempt.
#include "files.h"
#include "mcpCalls.h"
#include "regex.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;
	using reply = mcpClient::reply;

	Json python(const std::string& code, const Json::Object& others = {}) {
		return step("exec", {{"command", "python3"}, {"args", Json::list({"-c", code})}}).with(others);
	}

	reply retried(const testCase& test, const Json& repeated, const std::string& pattern, int attempts = 2) {
		Json::Object arguments = {{"interval", 0.1}, {"attempts", attempts}, {"step", repeated}};
		if(!pattern.empty()) arguments["until_pattern"] = pattern;
		return basedTools(test).call("ft_retry", arguments);
	}

	bool gaveUp(const reply& run) {
		return text::startsWith(run.text, "gave up after 2 attempts") && run.says(" never matched; ");
	}

	bool succeeded(const reply& run) {
		return text::startsWith(run.text, "succeeded on attempt 1 ");
	}

	Json search(const std::string& pattern) {
		return step("grep", {{"pattern", pattern}, {"files", Json::list({"VERSION"})}});
	}

	void sentencesThatQuote(testCase& test) {
		test.write("VERSION", "1.0\n");
		reply run = retried(test, search("server ready"), "server ready");
		test.check("the pattern a search did not find is no match of until_pattern", gaveUp(run), run.text);
		run = retried(test, search("server ready"), "no match");
		test.check("the tool's own words are one", succeeded(run), run.text);
		run = retried(test, search("c"), "no match");
		test.check("and stay whole when a short argument is a part of them", succeeded(run), run.text);
		test.write("VERSION", "server ready\n");
		run = retried(test, search("server ready"), "server ready");
		test.check("and so is what the search found", succeeded(run), run.text);
	}

	void refusalsThatQuote(testCase& test) {
		const Json read = step("show", {{"file", "server-ready.txt"}});
		reply run = retried(test, read, "server-ready");
		test.check("the name of a missing file is no match", gaveUp(run), run.text);
		run = retried(test, read, regex::quoted(files::nameOf(test.folder())));
		test.check("nor is the folder it was looked for in", gaveUp(run), run.text);
		run = retried(test, read, "no such file");
		test.check("what is said of the file is one", succeeded(run), run.text);
		run = retried(test, step("exec", {{"command", "./later/node"}}), "node");
		test.check("the name of a program that could not start is no match", gaveUp(run), run.text);
		run = retried(test, python("import sys; print('server up'); sys.exit(1)", {{"stdin", "server up"}}), "server up");
		test.check("what a program printed is one, whatever its arguments say", succeeded(run), run.text);
	}

	void linesLeftOut(testCase& test) {
		const reply run = retried(test, python("import sys\nfor n in range(100000): print('row', n)\nsys.exit(3)"), "");
		test.check("the lines not shown of a long output are counted in all of it",
			run.says("\nrow 39\n… 99960 more lines"), run.text);
		test.check("and those of an attempt before the last", run.says("\n  row 4\n… 99995 more lines"), run.text);
	}

	void longLine(testCase& test) {
		const reply run = retried(test, python("print('x' * 50000)"), "");
		test.check("a line too long to show is cut, and the rest of it counted", succeeded(run) && run.text.size() < 21000
			&& run.says("x\n… 30000 more bytes"), text::part(run.text, -200));
	}

	void filesNamed(testCase& test) {
		test.write("found.txt", "the words of the file\n");
		reply run = basedTools(test).pipe({step("retry", {{"step", python("print('found.txt')")}}),
			step("show", {{"pipe", "files"}})});
		test.check("a file the program named is read by the next step", run.says("the words of the file"), run.text);
		test.makeFolder("listed");
		test.makeFolder("listed/inner");
		run = basedTools(test).pipe({step("retry", {{"step", step("ls", {{"paths", Json::list({"listed"})}})}}),
			step("stat", {{"pipe", "files"}})});
		test.check("and so is a folder that a listing named", run.says("— 1 path in"), run.text);
	}

	void outputLost(testCase& test) {
		reply run = retried(test, python("import sys\nfor n in range(17): sys.stdout.write(('z' * 63 + '\\n') * 16384)"), "");
		test.check("the stdout that was not kept is told of", succeeded(run) && run.says(
			"\nnote: only the first 16MB of stdout were kept, and the 1048576 bytes after them are lost"), run.text);
		test.check("and nothing said to be cut that is counted as lines not shown", !run.says("output truncated"), run.text);
		run = retried(test, python("import sys\nfor n in range(60): sys.stderr.write(('y' * 99 + '\\n') * 1000)"), "");
		test.check("so is the stderr that was not kept",
			run.says("\nnote: only the last 2MB of stderr were kept, and the 3902848 bytes before them are lost"), run.text);
		test.check("and the one that a filter on the step reads", run.says("\nnote: stderr truncated: ")
			&& run.says(" cut; a filter on the step reads them too") && !run.says("a filter on this call"), run.text);
	}

	void rowsLeftOut(testCase& test) {
		for(int number = 100; number < 160; number++) test.write("many/f" + std::to_string(number) + ".txt", "x\n");
		const reply run = retried(test, step("ls", {{"paths", Json::list({"many"})}, {"limit", 50}}), "");
		test.check("the rows a limit left out are told of under an output that is not shown whole",
			run.says(" more lines\nnote: 10 more; limit=") && text::countOf(run.text, "note: 10 more") == 1, run.text);
	}

	void timeoutCut(testCase& test) {
		const std::string words = "ft_retry's own timeout left the last attempt ";
		const basedTools tools(test);
		reply run = tools.call("ft_retry", {{"timeout", 1}, {"step", python("import time; time.sleep(30)", {{"timeout", 30}})}});
		test.check("a program stopped by the timeout of ft_retry is not said to be stopped by its own",
			run.says("KILLED after 1 seconds") && run.says(words + "1 of its step's 30 seconds): "), run.text);
		run = tools.call("ft_retry", {{"timeout", 20}, {"attempts", 1},
			{"step", python("import time; time.sleep(30)", {{"timeout", 1}})}});
		test.check("one stopped by its own is", run.says("KILLED after 1 seconds") && !run.says(words), run.text);
		run = tools.call("ft_retry", {{"timeout", 1}, {"interval", 0.2}, {"step", python("import sys; sys.exit(3)")}});
		test.check("and one that failed by itself is not said to be stopped",
			text::startsWith(run.text, "gave up after ") && !run.says(words), run.text);
	}

	void endsOfALine(testCase& test) {
		const Json server = python("print('starting\\nready\\nserving')");
		reply run = retried(test, server, "^ready$");
		test.check("a pattern that would match a line of the output is told how", gaveUp(run)
			&& regex::matches("~\\nnote: .*\\^ and \\$ stand for the ends of the whole output, .*\\(\\?m\\)~", run.text), run.text);
		run = retried(test, server, "(?m)^ready$");
		test.check("and matches so", succeeded(run) && !run.says("note: "), run.text);
		run = retried(test, server, "^absent$");
		test.check("one that would not is told nothing", gaveUp(run) && !run.says("(?m)"), run.text);
	}

	const testGroup GROUP("mcp", {{"ft_retry over sentences that quote the step", sentencesThatQuote},
		{"ft_retry over refusals that quote the step", refusalsThatQuote},
		{"ft_retry counts the lines it leaves out", linesLeftOut}, {"ft_retry of a very long line", longLine},
		{"ft_retry hands on the files named", filesNamed}, {"ft_retry tells of output lost", outputLost},
		{"ft_retry tells of rows left out", rowsLeftOut}, {"ft_retry cuts a timeout", timeoutCut},
		{"ft_retry until a line", endsOfALine}});
}
