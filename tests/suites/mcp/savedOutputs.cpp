// Outputs of ft_pipe saved under a name (as) and read by later steps (from).
#include "basedCalls.h"
#include "files.h"
#include "process.h"
#include "regex.h"
#include "testEnvironment.h"

namespace {
	using basedCalls::parameters;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	// A program that adds an x to runs.txt each time it runs.
	void writeCounted(testCase& test) {
		test.write("counted.php", "<?php\nfile_put_contents('" + test.pathOf("runs.txt") + "', 'x', FILE_APPEND);\n"
			R"(echo "PASS a\nFAIL b\nsummary: 2 passed\n";)" "\n");
	}

	Json counted(parameters given = {}) {
		return step("run", {{"file", "counted.php"}}).with(Json::object(given));
	}

	void readByName(testCase& test) {
		if(process::find("php").empty()) return;
		writeCounted(test);
		test.makeFolder("temporary");
		testEnvironment::set("TMPDIR", test.pathOf("temporary"));
		const Json steps = Json::list({counted({{"as", "tests"}}),
			step("grep", {{"from", "tests"}, {"pipe", "text"}, {"pattern", "FAIL"}}),
			step("stats", {{"from", "tests"}, {"pipe", "text"}, {"pattern", "summary: (\\d+) passed"}}),
			step("show", {{"from", "tests"}, {"pipe", "text"}, {"last", 1}})});
		// The session ends by itself, so that all it is to remove is gone.
		const reply run = mcpSuite::stdioSession({mcpSuite::callLine(1, "ft_pipe",
			Json::object({{"base", test.folder()}, {"steps", steps}}))}, "/").reply(0);
		test.check("a named output is read by several later steps", !run.isError && run.says("FAIL b")
			&& regex::matches("~^sum\\s+2$~m", run.text) && run.says("summary: 2 passed"), run.text);
		test.same("and the step that made it ran once", test.read("runs.txt"), "x");
		test.check("a short saved output a later step reads is shown above the name that reads it", regex::matches(
			"~^# run counted\\.php as tests\\nsteps\\[0\\] \\(run\\): exit 0 [^\\n]*\\nPASS a\\nFAIL b\\nsummary: 2 passed\\n"
			"\\(saved as tests: 3 lines; read it with from:\"tests\"\\)$~m", run.text), run.text);
		test.check("a reading step's label names the output it reads", run.says("# grep FAIL < tests"), run.text);
		const Strings leftOver = files::names(test.pathOf("temporary")).value_or(Strings{"no folder"});
		test.check("no temporary file outlives the call", leftOver.empty(), text::join(", ", leftOver));
	}

	void longOutputs(testCase& test) {
		if(process::find("php").empty()) return;
		struct longOutput {
			std::string kind;
			std::string code;
			std::string shown;
		};
		const std::vector<longOutput> outputs = {
			{"six lines", R"(for($row = 1; $row <= 6; $row++) echo "row $row\n";)", "row 3"},
			{"one long line", R"(echo str_repeat("7 ", 250), "\n";)", "7 7"},
		};
		for(const longOutput& output : outputs) {
			const reply run = pipeInBase({step("run", {{"code", output.code}, {"as", "long"}}),
				step("stats", {{"from", "long"}, {"stats", "count"}, {"pattern", "(\\d+)"}})});
			test.check("a saved output of " + output.kind + " that a later step reads is not shown", !run.isError
				&& run.says("(saved as long: ") && regex::matches("~^steps\\[0\\] \\(run\\): exit 0 ~m", run.text)
				&& !text::contains(mcpSuite::lastStepText(run.text), output.shown), run.text);
		}
	}

	void savedListings(testCase& test) {
		for(int file = 1; file <= 12; file++) {
			test.write("saved-find-" + std::to_string(file) + ".txt", std::to_string(file) + "\n");
		}
		reply run = pipeInBase({step("find", {{"paths", Json::list({test.folder()})}, {"name", "saved-find-*"},
			{"as", "found"}}),
			step("stat", {{"pipe", "files"}, {"from", "found"}})});
		test.check("a saved output that is not a program's keeps its verdict line above the name that reads it", !run.isError
			&& regex::matches("~^12 files, [^\\n]*\\n\\(saved as found: 12 lines; read it with from:\"found\"\\)$~m", run.text),
			run.text);

		test.write("decl.php", "<?php\nfunction alpha() {\n\treturn 1;\n}\n");
		test.write("other.php", "<?php\nfunction beta() {\n\treturn 2;\n}\n");
		run = pipeInBase({step("grep", {{"pattern", "function"}, {"files", Json::list({"*.php"})}, {"files_only", true},
			{"as", "decls"}}),
			step("outline", {{"from", "decls"}, {"pipe", "files"}}),
			step("grep", {{"from", "decls"}, {"pipe", "files"}, {"pattern", "alpha"}})});
		test.check("a named list of files feeds several steps",
			!run.isError && run.says("2: function alpha") && run.says("decl.php:2:"), run.text);
	}

	Json numberRows() {
		return step("run", {{"code", R"(for($row = 1; $row <= 30; $row++) echo "row $row\n";)"}, {"as", "rows"}});
	}

	void readByNone(testCase& test) {
		if(process::find("php").empty()) return;
		writeCounted(test);
		reply run = pipeInBase({numberRows()});
		test.check("a saved output no step reads is shown",
			!run.isError && run.says("\nrow 1\n") && run.says("\nrow 30") && !run.says("saved as"), run.text);
		run = pipeInBase({counted({{"as", "tests"}}), numberRows(),
			step("grep", {{"from", "tests"}, {"pattern", "FAIL"}, {"as", "failures"}})});
		test.check("so is each of several, the last step's too", !run.isError && run.says("\nrow 30") && !run.says("1:FAIL b")
			&& run.says("2:FAIL b") && text::countOf(run.text, "saved as") == 1, run.text);
		const Strings texts = mcpCalls::sessionTexts({
			{"ft_pipe", Json::object({{"steps", Json::list({numberRows()})}})},
			{"ft_pipe", Json::object({{"steps", Json::list({step("grep", {{"from", "rows"}, {"pattern", "3"}})})}})}});
		test.check("a saved output ends with its call, so the next call cannot read it",
			texts.size() == 2 && text::contains(texts[1], "no earlier step saves an output as \"rows\""), Json(texts).plain());
	}

	void cappedAlike(testCase& test) {
		std::string lines;
		for(int latency = 1; latency <= 150; latency++) lines += "GET /a latency=" + std::to_string(latency) + "ms\n";
		test.write("latency.log", lines);
		const Json search = step("grep", {{"pattern", "latency=\\d+ms"}, {"files", Json::list({"latency.log"})},
			{"only_matching", true}});
		const reply unnamed = pipeInBase({search});
		const reply named = pipeInBase({search.with(Json::object({{"as", "latencies"}}))});
		test.check("and is capped as the same step without as is", unnamed.says("capped at 100 matches")
			&& text::replace(" as latencies", "", named.text) == unnamed.text, named.text);
	}

	void namesThatFail(testCase& test) {
		test.write("one.php", "<?php\n$one = 1;\n");
		test.write("two.php", "<?php\n$two = 2;\n");
		reply run = pipeInBase({step("show", {{"file", "one.php"}, {"as", "same"}}),
			step("show", {{"file", "two.php"}, {"as", "same"}})});
		test.check("a name can be saved only once", run.isError && run.says("same"), run.text);
		run = pipeInBase({step("grep", {{"pattern", "zzz"}, {"files", Json::list({"one.php"})}, {"as", "none"}}),
			step("show", {{"from", "none"}, {"pipe", "text"}})});
		test.check("a step reading an output its maker found nothing for says why",
			!run.isError && run.says("none has no output") && run.says("found nothing"), run.text);

		if(process::find("php").empty()) return;
		writeCounted(test);
		run = pipeInBase({counted(), step("grep", {{"from", "nope"}, {"pipe", "text"}, {"pattern", "x"}})});
		test.check("reading a name no earlier step saved is refused before anything runs",
			run.isError && run.says("nope") && !files::exists("runs.txt"), run.text);
	}

	const testGroup GROUP("mcp", {{"an output read by name", readByName}, {"long outputs read by name", longOutputs},
		{"listings read by name", savedListings}, {"saved outputs no step reads", readByNone},
		{"the cap of a saved output", cappedAlike},
		{"names that cannot be read or saved", namesThatFail}});
}
