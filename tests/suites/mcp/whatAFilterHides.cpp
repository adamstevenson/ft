// A filter says what was lost before it could sift, and names no wrong file for a line it kept.
#include "basedCalls.h"
#include "process.h"
#include "regex.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	Json::Object python(const std::string& code) {
		return {{"command", "python3"}, {"args", Json::list({"-c", code})}};
	}

	Json filtered(const Json::Object& call, const std::string& filter) {
		return Json(call).with(Json::object({{"filter", filter}}));
	}

	void longErrors(testCase& test) {
		const Json::Object many = python("import sys\nfor n in range(3000): print('row', n, 'of errors', file=sys.stderr)");
		reply run = callInBase("ft_exec", filtered(many, "^row (?:7|2999) "));
		test.check("a filter reads the start of a long stderr too", run.says("\nrow 7 of errors\nrow 2999 of errors\n")
			&& regex::matches("~\\nfilter kept 2 of 3000 lines$~", run.text), run.text);
		run = callInBase("ft_exec", Json(many));
		test.check("and the call without one says that it does", run.text.size() < 25000
			&& run.says(" earlier bytes of it were cut; a filter on this call reads them too"), text::part(run.text, -300));
		run = pipeInBase({step("exec", many).with(Json::object({{"filter", "^row 7 "}}))});
		test.check("so does that of a step", run.says("\nrow 7 of errors") && !run.says("truncated"), run.text);
		run = pipeInBase({step("exec", many).with(Json::object({{"filter", "^row 7 "}})),
			step("exec", {{"pipe", "text"}, {"command", "sort"}})});
		test.check("a step that feeds another shows the end of its stderr, and that this is not all of it",
			run.text.size() < 25000 && run.says("\nrow 2999 of errors") && run.says(" earlier bytes of it were cut\n"),
			text::part(run.text, 0, 400));
	}

	void errorsLost(testCase& test) {
		const Json::Object endless = python("import sys\nsys.stderr.write('early trouble\\n' + 'x' * 99 + '\\n')\n"
			"for n in range(60): sys.stderr.write(('y' * 99 + '\\n') * 1000)\nsys.stderr.write('late trouble\\n')");
		const std::string lost = "\nnote: only the last 2MB of stderr were kept, and the 3902975 bytes before them are lost";
		reply run = callInBase("ft_exec", filtered(endless, "trouble"));
		test.check("a filter tells of the stderr that was not kept, after its count", run.says("\nlate trouble\n")
			&& !run.says("early trouble") && regex::matches("~\\nfilter kept 1 of \\d+ lines\\nnote: ~", run.text)
			&& text::endsWith(run.text, lost), run.text);
		run = callInBase("ft_exec", filtered(endless, "no such row"));
		test.check("and does so when it kept nothing", run.says("\nfilter kept 0 of ") && text::endsWith(run.text, lost),
			text::part(run.text, -400));
	}

	void outputLost(testCase& test) {
		const Json::Object endless = python("import sys\nfor n in range(17): sys.stdout.write(('z' * 63 + '\\n') * 16384)");
		const std::string lost = "\nnote: only the first 16MB of stdout were kept, and the 1048576 bytes after them are lost";
		reply run = callInBase("ft_exec", filtered(endless, "no such row"));
		test.check("a filter tells of the stdout that was not kept", run.says("\nfilter kept 0 of 262144 lines")
			&& text::endsWith(run.text, lost), text::part(run.text, -400));
		run = callInBase("ft_exec", Json(endless));
		test.check("the bytes said to be read by a filter are those that were kept",
			run.says("output truncated: 16757216 more bytes of stdout were cut; a filter") && run.says(lost),
			text::part(run.text, -400));
	}

	void rowsNotShown(testCase& test) {
		for(int number = 10; number < 30; number++) test.write("d/f" + std::to_string(number) + ".txt", "same\n");
		reply run = callInBase("ft_ls", {{"paths", Json::list({"d"})}, {"limit", 5}, {"filter", "f29"}});
		test.check("a filter tells of the rows a limit left out", !run.says("d/f29.txt")
			&& regex::matches("~\\nfilter kept 0 of 5 lines.*\\nnote: 15 more; limit=20 shows them all$~s", run.text), run.text);
		run = callInBase("ft_grep", {{"files", Json::list({"d"})}, {"recursive", true}, {"pattern", "same"}, {"limit", 5},
			{"filter", "f29"}});
		test.check("and of the matches a search was capped at", run.says("\nnote: capped at 5 matches; "), run.text);
		const Json listing = step("ls", {{"paths", Json::list({"d"})}, {"limit", 5}});
		run = callInBase("ft_pipe", {{"steps", Json::list({listing})}, {"filter", "f29"}});
		test.check("a filter on a whole pipe tells which step left some out",
			text::endsWith(run.text, "\nnote: steps[0] (ls): 15 more; limit=20 shows them all"), run.text);
		run = callInBase("ft_pipe", {{"steps", Json::list({step("exec",
			python("for n in range(9000): print('row', n)"))})}, {"filter", "^row 8999$"}});
		test.check("and that it read only the part of an output the pipe shows",
			run.says("\nfilter kept 0 of ") && run.says("\nnote: steps[0] (exec): output truncated: "), run.text);
	}

	void namedLines(testCase& test) {
		test.write("a.txt", "one a\nother\n");
		test.write("b.txt", "one b\nother\n");
		const Json reads = step("show", {{"files", Json::list({"a.txt", "b.txt"})}});
		const auto areNamed = [](const reply& run) {
			return run.says("\na.txt: 1:one a\n") && run.says("\nb.txt: 1:one b\n");
		};
		reply run = pipeInBase({reads.with(Json::object({{"filter", "one"}}))});
		test.check("the lines a step's filter kept of several files name these", areNamed(run), run.text);
		run = callInBase("ft_stat", {{"paths", Json::list({"a.txt", "b.txt"})}, {"detail", true}, {"filter", "^size"}});
		test.check("and those of other tools that answer a block for each file",
			run.says("\na.txt: size ") && run.says("\nb.txt: size "), run.text);
	}

	void linesOfPrograms(testCase& test) {
		const std::string printed = "src/a.c: warning: a\\n\\nsrc/b.c: warning: b\\n\\nmake: *** error 1\\n";
		reply run = callInBase("ft_exec", filtered(python("print('" + printed + "')"), "error 1"));
		test.check("a line a program wrote is not given to a file of an earlier paragraph",
			run.says("\nmake: *** error 1\n"), run.text);
		if(process::find("php").empty()) return;
		for(const std::string name : {"p/a.php", "p/b.php"}) test.write(name, "<?php\necho \"" + printed + "\";\n");
		const Json::Object scripts = {{"paths", Json::list({"p"})}, {"name", "*.php"}};
		run = pipeInBase({step("find", scripts), step("run", {{"pipe", "files"}, {"filter", "error 1"}})});
		test.check("nor is one of several programs", text::countOf(run.text, "\nmake: *** error 1") == 2, run.text);
	}

	void dataOfSeveral(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("p/a.php", "<?php\necho 1;\n");
		test.write("p/b.php", "<?php\necho 2;\n");
		const reply run = pipeInBase({step("find", {{"paths", Json::list({"p"})}, {"name", "*.php"}}),
			step("run", {{"pipe", "files"}}), step("stats", {{"pipe", "text"}, {"stats", "count,sum"}})});
		test.check("the last line of one program does not run into the first of the next",
			mcpCalls::hasStatistic(run.text, "count", 2) && mcpCalls::hasStatistic(run.text, "sum", 3), run.text);
	}

	void namesHardToFind(testCase& test) {
		test.write("n/broken\nname.txt", "x\n");
		test.write("n/keep.txt", "x\n");
		const Json stat = step("stat", {{"pipe", "files"}});
		reply run = pipeInBase({step("ls", {{"paths", Json::list({"n"})}, {"filter", "keep"}}), stat});
		test.check("a file whose name holds a line break goes with its line", run.says("— 1 file in"), run.text);
		run = pipeInBase({step("ls", {{"paths", Json::list({"n"})}, {"filter", "broken"}}), stat});
		test.check("and stays with it", run.says("— 1 file in") && !run.says("keep.txt: "), run.text);
		test.write("m/one", "x\n");
		test.write("m/one two/inner", "x\n");
		run = pipeInBase({step("ls", {{"paths", Json::list({"m"})}, {"filter", "one two"}}), stat});
		test.check("a file is not found in the longer name of a folder", run.says("— 1 path in"), run.text);
	}

	const testGroup GROUP("mcp", {{"a filter over a long stderr", longErrors},
		{"a filter over a stderr that lost its start", errorsLost}, {"a filter over a stdout that lost its end", outputLost},
		{"a filter over rows not all shown", rowsNotShown}, {"filtered lines of several files", namedLines},
		{"filtered lines of programs", linesOfPrograms}, {"data of several runs", dataOfSeveral},
		{"names a filter has to find", namesHardToFind}});
}
