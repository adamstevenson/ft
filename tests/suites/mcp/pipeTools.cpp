// ft_test, ft_git_status, ft_tail, ft_json, ft_table, ft_diff, ft_archive, ft_tmp, ft_snapshot, ft_encoding, ft_decode
// and ft_secrets as steps of a pipe: each hands on raw rows, never its summary sentence, and takes piped text or files.
#include "files.h"
#include "mcpCalls.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::hasStatistic;
	using mcpCalls::hasTally;
	using mcpCalls::step;
	using mcpCalls::tallyOf;
	using mcpSuite::lastStepText;
	using mcpSuite::stateHome;

	Json linesOf(const std::string& file, const std::string& pattern) {
		return step("grep", {{"pattern", pattern}, {"files", Json::list({file})}});
	}

	Json filesWith(const std::string& pattern, const std::string& glob) {
		return step("grep", {{"pattern", pattern}, {"files", Json::list({glob})}, {"files_only", true}});
	}

	void failuresOfPhpTests(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("suite.php", "<?php\necho \"ok 1\\nFAIL [unit] adds\\n     got 2\\nFAIL [unit] parses\\n     got x\\n\\n"
			"5 passed, 2 failed\\n\";\nexit(1);\n");
		const mcpClient::reply run = basedTools(test).pipe({step("test", {{"file", "suite.php"}}),
			tallyOf("^\\[unit\\] (\\w+)")});
		test.check("ft_test feeds its failures, not its verdict, to the next step",
			!run.isError && hasTally(run.text, 1, "adds") && run.says("2 values from 2 lines"), run.text);
	}

	void testCommand(testCase& test) {
		test.write("suite.py", "print('ok 1\\nFAIL [unit] adds\\n     got 2\\nFAIL [unit] parses\\n     got x\\n\\n"
			"5 passed, 2 failed')\nraise SystemExit(1)\n");
		const mcpClient::reply run = basedTools(test).call("ft_test", {{"command", Json::list({"python3", "suite.py"})}});
		test.check("ft_test runs a command in base when dir is not given",
			!run.isError && text::startsWith(run.text, "5 passed, 2 failed in"), run.text);
	}

	void changesOfRepository(testCase& test) {
		for(const std::string name : {"a", "b", "c"}) test.write(name + ".txt", name + "\n");
		programAnswer::ofShell("git init -q && git add a.txt b.txt");
		const mcpClient::reply run = basedTools(test).pipe({step("git_status"),
			tallyOf("\\t(staged|unstaged|untracked)\\t")});
		test.check("ft_git_status feeds path, area and change rows to the next step",
			!run.isError && hasTally(run.text, 2, "staged") && hasTally(run.text, 1, "untracked"), run.text);
	}

	void tailOfALog(testCase& test) {
		test.write("app.log", "INFO start\nERROR boom\nINFO done\n");
		const mcpClient::reply run = basedTools(test).pipe({step("tail", {{"file", "app.log"}, {"cursor", "pipe"}}),
			step("grep", {{"pipe", "text"}, {"pattern", "ERROR|INFO"}})});
		test.check("ft_tail feeds the log lines themselves to the next step", !run.isError && run.says("— 3 lines in")
			&& run.says("ERROR boom") && !text::contains(lastStepText(run.text), "later calls"), run.text);
		test.check("ft_tail keeps its cursor under the server's XDG_STATE_HOME",
			files::matching(stateHome() + "/ft/tail/*.json").size() == 1,
			text::join(" ", files::matching(stateHome() + "/ft/tail/*")));
	}

	void jsonAndTables(testCase& test) {
		// ft_grep is the source: it hands on the file's lines alone.
		test.write("data.json", "{\n    \"items\": [\n        {\n            \"n\": 4\n        },\n"
			"        {\n            \"n\": 6\n        }\n    ]\n}");
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({linesOf("data.json", "."),
			step("json", {{"pipe", "text"}, {"path", "items[*].n"}}),
			step("stats", {{"pipe", "text"}, {"stats", "sum"}})});
		test.check("ft_json reads piped text and feeds the selected values to ft_stats",
			!run.isError && hasStatistic(run.text, "sum", 10), run.text);
		test.write("people.csv", "name,score\na,10\nb,20\nc,30\nd,40\ne,50\nf,60\n");
		run = tools.pipe({step("table", {{"file", "people.csv"}, {"columns", "score"}}),
			step("stats", {{"pipe", "text"}, {"stats", "count,sum"}})});
		test.check("ft_table feeds every row, past its display limit, as clean cells",
			!run.isError && hasStatistic(run.text, "count", 6) && hasStatistic(run.text, "sum", 210), run.text);
		run = tools.pipe({linesOf("people.csv", "^(name|[a-c]),"),
			step("table", {{"pipe", "text"}, {"where", Json::list({"score>10"})}})});
		test.check("ft_table reads piped CSV", !run.isError && run.says("2 of 3 rows match score>10"), run.text);
	}

	void differences(testCase& test) {
		test.write("expected.txt", "one\ntwo\n");
		test.write("actual.txt", "one\nTWO\nthree\n");
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({linesOf("actual.txt", "^(one|TWO)$"),
			step("diff", {{"pipe", "text"}, {"file", "expected.txt"}})});
		test.check("ft_diff compares piped text with a file",
			!run.isError && run.says("expected.txt and stdin differ in 1 place (+1 −1 lines)"), run.text);
		run = tools.pipe({step("diff", {{"file", "expected.txt"}, {"against", "actual.txt"}}),
			step("grep", {{"pipe", "text"}, {"pattern", "^\\+[a-zA-Z]"}})});
		test.check("ft_diff feeds the diff lines to the next step", !run.isError && run.says("+TWO") && run.says("+three")
			&& !text::contains(lastStepText(run.text), "differ in"), run.text);
	}

	// A file with CRLF line ends, one with "hello world" in Base64, and one with what looks like a GitHub token.
	void writeSources(testCase& test) {
		test.write("src/a.txt", "alpha\r\nbeta\r\n");
		test.write("src/b.txt", "aGVsbG8gd29ybGQ=\n");
		test.write("src/app.js", "const t = 'ghp_" + text::repeat("A1b2", 9) + "';\n");
	}

	void archives(testCase& test) {
		writeSources(test);
		const basedTools tools(test);
		const Json sources = Json::list({"src"});
		mcpClient::reply run = tools.call("ft_archive",
			{{"action", "create"}, {"archive", "src.tar.gz"}, {"paths", sources}});
		test.check("ft_archive creates an archive through the MCP face",
			!run.isError && text::startsWith(run.text, "created src.tar.gz"), run.text);
		test.write("src/b.txt", "aGVsbG8gd29ybGQ!\n");
		tools.call("ft_archive", {{"action", "create"}, {"archive", "later.zip"}, {"paths", sources}});
		run = tools.call("ft_archive", {{"action", "compare"}, {"archive", "src.tar.gz"}, {"against", "later.zip"}});
		test.check("ft_archive compares two archives through the MCP face", !run.isError
			&& text::startsWith(run.text, "src.tar.gz and later.zip differ: 1 file whose content changed"), run.text);
		run = tools.call("ft_archive",
			{{"action", "compare"}, {"archive", "src.tar.gz"}, {"paths", Json::list({"src.tar.gz"})}});
		test.check("ft_archive takes the second archive in paths too, and identical archives are no error",
			!run.isError && run.says("hold the same"), run.text);
		run = tools.pipe({step("archive", {{"action", "list"}, {"archive", "src.tar.gz"}}),
			step("stats", {{"pipe", "text"}, {"pattern", "\\t(\\d+)$"}, {"stats", "sum"}})});
		test.check("ft_archive list hands on name TAB bytes, so stats sums the sizes",
			!run.isError && hasStatistic(run.text, "sum", 84), run.text);
	}

	void temporaryAndSaved(testCase& test) {
		writeSources(test);
		mcpClient::reply run = mcpSuite::callPipe(Json::list({step("tmp", {{"name", "out.txt"}}),
			step("grep", {{"pipe", "text"}, {"pattern", "out\\.txt"}})}));
		test.check("ft_tmp hands on the bare path of what it made", !run.isError && run.says(mcpSuite::jobFolder() + "/tmp/")
			&& !text::contains(lastStepText(run.text), "created"), run.text);
		run = basedTools(test).pipe({filesWith("a", "src/*.txt"), step("snapshot", {{"pipe", "files"}, {"action", "save"}})});
		test.check("ft_snapshot saves the files a grep names",
			!run.isError && run.says("saved snapshot") && run.says("2 files"), run.text);
	}

	void encodings(testCase& test) {
		writeSources(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({filesWith("alpha", "src/*.txt"), step("encoding", {{"pipe", "files"}})});
		test.check("ft_encoding reads the files a grep names",
			!run.isError && run.says("src/a.txt: ASCII; no BOM; CRLF line endings (2)"), run.text);
		run = tools.pipe({step("encoding", {{"files", Json::list({"src/*.txt"})}}),
			step("grep", {{"pipe", "text"}, {"pattern", "CRLF"}})});
		test.check("ft_encoding hands on path TAB charset TAB endings rows, not its summary", !run.isError
			&& run.says("src/a.txt\tASCII\tCRLF") && !text::contains(lastStepText(run.text), "checked"), run.text);
	}

	void decoding(testCase& test) {
		writeSources(test);
		const basedTools tools(test);
		const Json encoded = linesOf("src/b.txt", "^\\S+=$").with(Json::object({{"only_matching", true}}));
		mcpClient::reply run = tools.pipe({encoded, step("decode", {{"pipe", "text"}})});
		test.check("ft_decode decodes piped text", !run.isError && run.says("hello world"), run.text);
		run = tools.pipe({step("decode", {{"text", "aGVsbG8gd29ybGQ="}, {"as", "plain"}}),
			step("grep", {{"from", "plain"}, {"pattern", "world"}})});
		test.check("and saves its output under an as that a later step reads",
			!run.isError && run.says("1:hello world"), run.text);
		// A program that ends its output without a line end, which would be encoded too.
		const Json greeting = step("exec", {{"command", "python3"}, {"args", Json::list({"-c", "print('hi', end='')"})}});
		run = tools.pipe({greeting, step("decode", {{"pipe", "text"}, {"as", "hex"}, {"encode", true}})});
		test.check("a decode step keeps its own as, the format", !run.isError && run.says("6869"), run.text);
	}

	void secretsFound(testCase& test) {
		writeSources(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({filesWith("ghp_", "src/*"), step("secrets", {{"pipe", "files"}})});
		test.check("ft_secrets scans the files a grep names",
			!run.isError && run.says("1 likely secret in 1 file"), run.text);
		run = tools.pipe({step("secrets", {{"files", Json::list({"src"})}}), tallyOf("\\t([A-Za-z ]+)\\t")});
		test.check("ft_secrets hands on location TAB kind rows, so tally counts kinds, not the verdict", !run.isError
			&& run.says("GitHub token") && !text::contains(lastStepText(run.text), "do not share"), run.text);
	}

	const testGroup GROUP("mcp", {{"failures of PHP tests in a pipe", failuresOfPhpTests},
		{"ft_test of a command", testCommand}, {"ft_git_status in a pipe", changesOfRepository},
		{"ft_tail in a pipe", tailOfALog},
		{"ft_json and ft_table in a pipe", jsonAndTables}, {"ft_diff in a pipe", differences},
		{"ft_archive in a pipe", archives}, {"ft_tmp and ft_snapshot in a pipe", temporaryAndSaved},
		{"ft_encoding in a pipe", encodings},
		{"ft_decode in a pipe", decoding}, {"ft_secrets in a pipe", secretsFound}});
}
