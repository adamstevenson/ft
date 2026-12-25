// ft_pipe: which steps it takes, how the output of one reaches the next, and how the reply is laid out.
#include "basedCalls.h"
#include "files.h"
#include "process.h"
#include "regex.h"

namespace {
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	const std::string CART = "<?php\nclass Cart {\n"
		"\tpublic static function total(array $prices) {\n\t\treturn array_sum($prices);\n\t}\n}\n";

	void writeFiles(testCase& test) {
		test.write("one.php", "<?php\n$one = 1;\n");
		test.write("two.php", "<?php\n$two = 2;\n");
		test.write("report.php", R"(<?php echo "PASS a\nFAIL b\nPASS c\nsummary: 2 passed, 1 failed\n";)");
	}

	Json report() {
		return step("run", {{"file", "report.php"}});
	}

	Json gitIn(const std::string& repository, const Strings& arguments) {
		return step("git", {{"dir", repository}, {"args", arguments}});
	}

	void outputOfRuns(testCase& test) {
		if(process::find("php").empty()) return;
		writeFiles(test);
		reply run = pipeInBase({report(), step("grep", {{"pipe", true}, {"pattern", "FAIL|summary"}})});
		test.check("ft_pipe pipes a run into grep, like php x.php | grep",
			!run.isError && run.says("FAIL b") && run.says("summary:") && !run.says("PASS a"), run.text);
		run = pipeInBase({report(), step("show", {{"pipe", true}, {"last", 1}})});
		test.check("ft_pipe pipes a run into show last=N, like | tail -1",
			!run.isError && run.says("summary: 2 passed") && !run.says("FAIL b"), run.text);
		run = pipeInBase({report(), step("show", {{"pipe", "text"}, {"clip", 4}})});
		test.check("a piped show with clip cuts any command's output, like | cut -c1-N",
			!run.isError && run.says("PASS… [+2B]"), run.text);
		run = pipeInBase({report(), step("grep", {{"pipe", "text"}, {"pattern", "FAIL|summary"}})});
		test.check("a segment starts with a label naming its steps and how much was piped in",
			regex::matches("~^# run report\\.php \\| grep \"FAIL\\|summary\" — \\d+ lines in$~m", run.text), run.text);
		run = pipeInBase({report(), step("tally", {{"pipe", "text"}, {"pattern", "^(PASS|FAIL)"}})});
		test.check("ft_tally counts a command's output as a pipe step",
			!run.isError && regex::matches("~^\\s+2  PASS$~m", run.text), run.text);
		run = pipeInBase({report(), step("show", {{"pipe", "text"}}),
			step("grep", {{"pipe", "text"}, {"pattern", "ft-pipe-"}})});
		test.check("a step fed through a temporary file hands on (piped), never the temporary path", !run.isError
			&& run.says("steps[2] (grep): no match for") && run.says("steps[1] (show): (piped): lines 1-4"), run.text);
	}

	void nothingFound(testCase& test) {
		if(process::find("php").empty()) return;
		writeFiles(test);
		const reply run = pipeInBase({report(), step("grep", {{"pipe", "text"}, {"pattern", "NOTHERE"}}),
			step("show", {{"pipe", "text"}, {"last", 1}})});
		test.check("a step that finds nothing stops its segment and says so", !run.isError
			&& run.says("steps[1] (grep): no match for NOTHERE in (piped) in the 4 lines") && run.says("steps[2] did not run")
			&& !run.says("summary:"), run.text);
		test.check("a step that finds nothing shows the first lines it was piped, to fit the pattern to", regex::matches(
			"~steps\\[2\\] did not run\\nfirst lines of \\(piped\\), to fit the pattern to:\\n[^\\n]+\\n[^\\n]+~", run.text),
			run.text);
	}

	void inputOfRuns(testCase& test) {
		if(process::find("php").empty()) return;
		writeFiles(test);
		test.write("upper.php", "<?php\necho strtoupper(stream_get_contents(STDIN));\n");
		reply run = basedCalls::callInBase("ft_run", {{"file", "upper.php"}, {"stdin", "abc"}});
		test.check("ft_run hands stdin to the script, like echo abc | php upper.php",
			!run.isError && run.says("ABC"), run.text);
		run = pipeInBase({step("show", {{"file", "one.php"}}), step("run", {{"pipe", "text"}, {"file", "upper.php"}})});
		test.check("piped text reaches a run as its stdin", !run.isError && run.says("$ONE = 1;"), run.text);
		run = pipeInBase({step("run", {{"code", R"(echo "one.php\n.\nnone.php\n";)"}}), step("stat", {{"pipe", "text"}})});
		test.check("a program's lines name the files and folders stat reads",
			!run.isError && run.says("— 2 paths in"), run.text);
	}

	void gitSteps(testCase& test) {
		const std::string repository = mcpSuite::committedRepository(test, CART);
		reply run = mcpSuite::callPipe(Json::list({gitIn(repository, {"log", "--oneline", "-5"}),
			step("show", {{"pipe", true}, {"start", 1}, {"end", 1}})}));
		test.check("ft_pipe pipes git into show, like git log | head -1",
			!run.isError && text::contains(text::trim(run.text), "\n") && !run.says("\n2:"), run.text);
		run = mcpSuite::callPipe(Json::list({gitIn(repository, {"show", "HEAD:cart.php"}),
			step("def", {{"pipe", "text"}, {"name", "total"}})}));
		test.check("piped text reaches any tool with a file parameter: git show into def",
			!run.isError && run.says("public static function total(array $prices)"), run.text);
		run = mcpSuite::callPipe(Json::list({gitIn(repository, {"commit", "-m", "x"})}));
		test.check("ft_pipe refuses a git commit, which belongs to ft_git and its review gate",
			run.isError && run.says("commit"), run.text);
		const std::string written = test.pathOf("diff-output.txt");
		run = mcpSuite::callPipe(Json::list({gitIn(repository, {"diff", "--output=" + written})}));
		test.check("ft_pipe refuses git diff --output, which would write a file",
			run.isError && run.says("--output") && !files::exists(written), run.text);
	}

	void segments(testCase& test) {
		writeFiles(test);
		test.write("long.txt", "1\n2\n3\n");
		reply run = pipeInBase({step("show", {{"file", "long.txt"}, {"start", 2}, {"end", 2}}),
			step("grep", {{"pattern", "two"}, {"files", Json::list({"two.php"})}})});
		const Strings parts = text::split("\n----\n", run.text);
		test.check("ft_pipe steps without pipe are separate segments with ---- between", !run.isError && parts.size() == 2
			&& text::contains(parts[0], "2:2") && text::contains(parts[1], "two.php"), run.text);
		run = pipeInBase({step("show", {{"file", "missing.php"}}), step("grep", {{"pipe", true}, {"pattern", "x"}}),
			step("show", {{"file", "one.php"}})});
		test.check("a failed step reports in place and the next segment still runs",
			!run.isError && run.says("steps[0]") && run.says("$one = 1;"), run.text);
		run = basedCalls::callInBase("ft_pipe", {{"steps", Json::list({step("show", {{"file", "one.php"}})}).plain()}});
		test.check("ft_pipe accepts steps as a JSON string", !run.isError && run.says("$one = 1;"), run.text);
	}

	void inputOfOtherTools(testCase& test) {
		writeFiles(test);
		const Json one = step("show", {{"file", "one.php"}});
		reply run = pipeInBase({one, step("ls", {{"pipe", "text"}, {"paths", Json::list({"."})}})});
		test.check("text piped to a tool that takes only files is read as files",
			!run.isError && run.says("— 1 file in") && run.says("one.php"), run.text);
		run = pipeInBase({one, step("sys", {{"pipe", "text"}})});
		test.check("a tool that reads no input says so", run.isError && run.says("steps[1]: sys reads no input"), run.text);
		run = pipeInBase({step("mcp__ftmcp__ft_show", {{"pipe", "text"}, {"file", "one.php"}})});
		test.check("a step takes a tool's full MCP name", !run.isError && run.says("$one = 1;"), run.text);
		test.check("a first step with a pipe runs without it, saying so",
			run.says("note: steps[0] (show): pipe was ignored: no step comes before the first"), run.text);
	}

	void refusedSteps(testCase& test) {
		writeFiles(test);
		reply run = pipeInBase({step("batch")});
		test.check("ft_pipe refuses an editing tool", run.isError && run.says("batch"), run.text);
		run = pipeInBase({step("rm", {{"file", "one.php"}}), step("sys")});
		test.check("ft_pipe sends rm to ft_rm and says no step ran", run.isError
			&& run.says("rm cannot be a step, so no step ran; call ft_rm by itself") && !run.says("ft_batch"), run.text);
		run = pipeInBase({step("rm", {{"file", "one.php"}, {"as", "gone"}}),
			step("grep", {{"from", "gone"}, {"pattern", "x"}}),
			step("git", {{"args", "log | head"}}), step("nosuch")});
		test.check("ft_pipe names every step that cannot run at once, and none for reading the output of one", run.isError
			&& text::countOf(run.text, "steps[") == 3 && text::startsWith(run.text, "steps[0]: rm cannot be a step")
			&& run.says("\nsteps[2]: args is one git command") && run.says("\nsteps[3]: there is no ft_nosuch"), run.text);
		const Json shell = step("exec", {{"command", "bash"}, {"args", Json::list({"-c", "true"})}});
		run = pipeInBase({shell, shell, shell, shell});
		test.check("a refusal that several steps share is said once", run.isError
			&& text::countOf(run.text, "does not run bash") == 1 && run.says("steps[3] (exec): failed as steps[0] (exec) did"),
			run.text);
	}

	const testGroup GROUP("mcp", {{"output of a run piped on", outputOfRuns}, {"a step that finds nothing", nothingFound},
		{"text piped into a run", inputOfRuns}, {"git as a step", gitSteps}, {"segments of a pipe", segments},
		{"text piped into other tools", inputOfOtherTools}, {"steps that are refused", refusedSteps}});
}
