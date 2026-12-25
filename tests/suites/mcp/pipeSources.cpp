// Every source hands on clean data inside ft_pipe: each check proves that only the source's data arrived, and no
// heading, total, status line, cap note or advice was counted, read as a value or as a file.
#include "fakeServers.h"
#include "mcpCalls.h"
#include "regex.h"

#include <unistd.h>

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::hasStatistic;
	using mcpCalls::hasTally;
	using mcpCalls::step;
	using mcpCalls::tallyOf;
	using mcpSuite::lastStepText;

	const Json TALLY_ALL = step("tally", {{"pipe", "text"}});
	const Json COUNT_AND_SUM = step("stats", {{"pipe", "text"}, {"stats", "count,sum"}});

	void writeWords(testCase& test) {
		test.write("words.txt", "x\ny\nx\n");
	}

	void writeSizes(testCase& test) {
		test.write("sizes/two.txt", "2\n");
		test.write("sizes/four.txt", "444\n");
	}

	void writeDeclarations(testCase& test) {
		test.write("decl.php", "<?php\nclass Grid {\n\tfunction alpha() {\n\t\treturn 7;\n\t}\n}\n");
	}

	void phpPrograms(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("numbers.php", "<?php\necho \"10\\n20\\n30\\n\";\n");
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("run", {{"file", "numbers.php"}}), COUNT_AND_SUM});
		test.check("run | stats counts the program's output, not the numbers in its "
			"\"exit 0 (0.04s, timeout 300s)\" status line",
			!run.isError && hasStatistic(run.text, "count", 3) && hasStatistic(run.text, "sum", 60), run.text);
		run = tools.call("ft_run", {{"file", "numbers.php"}});
		test.check("a plain ft_run call still opens with its status line", !run.isError
			&& regex::matches("~^exit 0 \\([\\d.]+s, timeout \\d+s\\)\\n10\\n20\\n30$~", run.text), run.text);
	}

	void otherPrograms(testCase& test) {
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("exec", {{"command", "sort"}, {"stdin", "3\n1\n2\n"}}), COUNT_AND_SUM});
		test.check("exec | stats counts the program's output alone",
			!run.isError && hasStatistic(run.text, "count", 3) && hasStatistic(run.text, "sum", 6), run.text);
		const std::string repository = mcpSuite::committedRepository(test, "<?php\n$total = 0;\n");
		const Json commits = Json::list({"rev-parse", "HEAD", "HEAD"});
		run = tools.pipe({step("git", {{"dir", repository}, {"args", commits}}), TALLY_ALL});
		test.check("git | tally counts git's lines, not its exit line",
			!run.isError && run.says("2 values from 2 lines, 1 distinct"), run.text);
	}

	void shownLines(testCase& test) {
		writeWords(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("show", {{"file", "words.txt"}}), TALLY_ALL});
		test.check("show | tally counts the file's lines, not its header or line numbers",
			!run.isError && run.says("3 values from 3 lines, 2 distinct") && hasTally(run.text, 2, "x"), run.text);
		run = tools.pipe({step("show", {{"file", "words.txt"}, {"hex", true}}), tallyOf("^(\\w+)")});
		test.check("show hex | tally reads the dump rows alone",
			!run.isError && run.says("1 value from 1 line,") && hasTally(run.text, 1, "00000000"), run.text);
		run = tools.pipe({step("grep", {{"pattern", "x"}, {"files", Json::list({"words.txt"})}}), TALLY_ALL});
		test.check("grep | tally counts the matched lines, not path:line rows",
			!run.isError && hasTally(run.text, 2, "x") && !text::contains(lastStepText(run.text), "words.txt"), run.text);
	}

	void listedFiles(testCase& test) {
		writeWords(test);
		writeSizes(test);
		const basedTools tools(test);
		const Json listing = step("ls", {{"paths", Json::list({"sizes"})}});
		mcpClient::reply run = tools.pipe({listing,
			step("stats", {{"pipe", "text"}, {"pattern", "\\t(\\d+)\\t"}, {"stats", "count,sum"}})});
		test.check("ls | stats sums the raw sizes, not the totals line",
			!run.isError && hasStatistic(run.text, "count", 2) && hasStatistic(run.text, "sum", 6), run.text);
		const Json searchForFour = step("grep", {{"pipe", "files"}, {"pattern", "4"}});
		run = tools.pipe({listing, searchForFour});
		test.check("ls pipe:\"files\" | grep reads the files listed",
			!run.isError && run.says("sizes/four.txt:1:444") && !run.says("two.txt"), run.text);
		const Json folders = step("find", {{"paths", Json::list({"."})}, {"type", "d"}});
		run = tools.pipe({folders, step("stat", {{"pipe", "files"}})});
		test.check("find type=d pipe:\"files\" | stat reads the folders listed",
			!run.isError && regex::matches("~^sizes: a folder of~m", run.text), run.text);
		run = tools.pipe({folders, searchForFour});
		test.check("find type=d pipe:\"files\" | grep says the step named only folders, and which tools take them",
			run.isError && run.says("named only") && run.says("folders are for ft_stat, ft_ls, ft_du, ft_find"), run.text);
	}

	void countsHandedOn(testCase& test) {
		writeWords(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("stats", {{"numbers", Json::list({10, 20, 30})}}),
			step("grep", {{"pipe", "text"}, {"pattern", "^\\w+\\t"}})});
		test.check("stats | grep reads name TAB value rows, not the numbers-from-lines header",
			!run.isError && run.says("sum\t60") && !text::contains(lastStepText(run.text), "numbers from"), run.text);
		run = tools.pipe({step("tally", {{"files", Json::list({"words.txt"})}}), COUNT_AND_SUM});
		test.check("tally | stats sums the counts, not the values-from-lines header",
			!run.isError && hasStatistic(run.text, "count", 2) && hasStatistic(run.text, "sum", 3), run.text);
		run = tools.pipe({step("wait", {{"file", "words.txt"}}), tallyOf("^(\\w+)\\t")});
		test.check("wait | tally reads the outcome record",
			!run.isError && run.says("1 value from 1 line,") && hasTally(run.text, 1, "met"), run.text);
		run = tools.pipe({step("time", {{"at", "1733670000"}, {"zones", Json::list({"America/New_York"})}}),
			step("grep", {{"pipe", "text"}, {"pattern", "T\\d\\d:00:00"}})});
		test.check("time | grep reads zone TAB ISO rows, not the epoch line or its note",
			!run.isError && run.says("America/New_York\t2024-12-08T10:00:00-05:00") && !run.says("ISO 8601"), run.text);
	}

	void declarations(testCase& test) {
		writeDeclarations(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("outline", {{"file", "decl.php"}}), tallyOf("^\\s*(\\w+)")});
		test.check("outline | tally reads the declarations, not the file header",
			!run.isError && run.says("2 values from 2 lines") && !run.says("line(s)"), run.text);
		run = tools.pipe({step("def", {{"name", "alpha"}, {"file", "decl.php"}}), COUNT_AND_SUM});
		test.check("def | stats reads the body, not the header's line count or the line numbers",
			!run.isError && hasStatistic(run.text, "count", 1) && hasStatistic(run.text, "sum", 7), run.text);
		run = tools.pipe({step("index", {{"dir", "."}}), TALLY_ALL});
		test.check("index | tally reads path:line TAB declaration rows, not the totals line",
			!run.isError && !run.says("file(s)") && run.says("decl.php:3\tfunction alpha() {"), run.text);
		run = tools.pipe({step("show", {{"file", "decl.php"}, {"from", "/function/"}, {"to", "/^\t}/"}}), TALLY_ALL});
		test.check("a step whose tool has a from of its own (show, mv, cp) keeps it "
			"when no step saved an output by that name",
			!run.isError && run.says("3 values from 3 lines"), run.text);
	}

	void processesAndPorts(testCase& test) {
		const basedTools tools(test);
		const std::string marker = "ftmcp-grid-marker-" + std::to_string(::getpid());
		const startedProgram sleeper = startedProgram::sleeper({marker});
		mcpClient::reply run = tools.pipe({step("ps", {{"pattern", marker}}), tallyOf("^\\d+(?:\\t[^\\t]*){6}\\t(\\S+)")});
		test.check("ps | tally reads the process rows, command last, not the heading or count",
			!run.isError && run.says("1 value from 1 line,") && run.says("/bin/sh"), run.text);
		run = tools.pipe({step("kill", {{"pattern", marker}}), tallyOf("^\\d+\\t(\\w+)")});
		test.check("kill | tally reads pid TAB outcome rows, not the count line",
			!run.isError && run.says("1 value from 1 line,") && hasTally(run.text, 1, "ended"), run.text);
		const loopbackSocket listener;
		run = tools.pipe({step("port"), tallyOf("^(\\S+)")});
		test.check("port | tally reads proto TAB address rows, not the heading, warnings or count", !run.isError
			&& regex::matches("~^\\s+\\d+  tcp$~m", run.text) && !run.says("PROTO") && !run.says("  #"), run.text);
	}

	fakeServer textServer() {
		return fakeServer::web([](const webRequest&) -> webReply {
			return {.headers = {{"Content-Type", "text/plain"}}, .body = "alpha 1\nbeta 2\n"};
		});
	}

	// Piped lines fill a tool's primary list (http urls, reach targets), so a dependent step costs no turn.
	void portsOfAFile(testCase& test) {
		const fakeServer web = textServer();
		const std::string open = "127.0.0.1:" + web.portText();
		const std::string closedPort = std::to_string(loopbackSocket::unusedPort());
		test.write("services.conf", "[web]\nport = " + web.portText() + "\nenabled = yes\n[db]\nport = " + closedPort
			+ "\nenabled = no\n");
		const basedTools tools(test);
		const Json ports = step("grep", {{"files", Json::list({"services.conf"})}, {"pattern", "port = (\\d+)"},
			{"only_matching", true}});
		mcpClient::reply run = tools.pipe({ports, step("reach", {{"pipe", "text"}, {"host", "127.0.0.1"}})});
		test.check("grep -o | reach host= tests each port a config lists, one target per line", !run.isError
			&& run.says("1 of 2 reached: " + open) && run.says("cannot reach 127.0.0.1:" + closedPort), run.text);
		run = tools.pipe({ports.with(Json::object({{"as", "ports"}})),
			step("reach", {{"from", "ports"}, {"targets", Json::list({open})}, {"host", "127.0.0.1"}})});
		test.check("reach reads a named output after its own targets",
			!run.isError && run.says("2 of 3 reached: " + open + ", " + open), run.text);
	}

	void pagesOfAFile(testCase& test) {
		const fakeServer web = textServer();
		const std::string url = web.url();
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("http", {{"url", url + "/"}}), COUNT_AND_SUM});
		test.check("http | stats reads the body, not the status line, headers or timing",
			!run.isError && hasStatistic(run.text, "count", 2) && hasStatistic(run.text, "sum", 3), run.text);
		test.write("manifest.json", R"({"items":[{"path":"/a","enabled":true},{"path":"/b","enabled":false},)"
			R"({"path":"c","enabled":true}]})");
		const Json enabledPaths = step("json", {{"file", "manifest.json"}, {"path", "items[*]"}, {"where", "enabled=true"},
			{"pick", "path"}});
		run = tools.pipe({enabledPaths, step("http", {{"pipe", "text"}, {"base_url", url}})});
		test.check("json pick | http base_url fetches the enabled items' paths", !run.isError
			&& run.says("GET " + url + "/a → 200 OK") && run.says("GET " + url + "/c → 200 OK")
			&& !run.says(url + "/b"), run.text);
		run = tools.pipe({enabledPaths.with(Json::object({{"as", "paths"}})),
			step("http", {{"from", "paths"}, {"base_url", url}, {"urls", Json::list({url + "/own"})}})});
		test.check("http reads a named output after its own urls", !run.isError && run.says("3 requests: 3× 200 OK")
			&& run.says("GET " + url + "/own → 200 OK"), run.text);
	}

	void changedFiles(testCase& test) {
		writeWords(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("mkdir", {{"paths", Json::list({"made", "made/deep"})}}),
			step("ls", {{"pipe", "files"}})});
		test.check("mkdir pipe:\"files\" | ls lists the folders it made", !run.isError && run.says("\n0 files, 1 dir")
			&& !text::contains(lastStepText(run.text), "created"), run.text);
		run = tools.pipe({step("cp", {{"from", "words.txt"}, {"to", "made/copy.txt"}}),
			step("grep", {{"pipe", "files"}, {"pattern", "y"}})});
		test.check("cp pipe:\"files\" | grep reads the copy", !run.isError && run.says(" in made/copy.txt\n2:y"), run.text);
		run = tools.pipe({step("mv", {{"from", "made/copy.txt"}, {"to", "made/moved.txt"}}),
			step("show", {{"pipe", "files"}})});
		test.check("mv pipe:\"files\" | show reads the moved file",
			!run.isError && run.says("made/moved.txt") && run.says("3:x"), run.text);
	}

	const testGroup GROUP("mcp", {{"piped output of ft_run", phpPrograms}, {"piped output of programs", otherPrograms},
		{"piped lines of a file", shownLines}, {"piped lists of files", listedFiles}, {"piped counts", countsHandedOn},
		{"piped declarations", declarations}, {"piped processes and ports", processesAndPorts},
		{"piped ports of a file", portsOfAFile}, {"piped pages", pagesOfAFile}, {"piped changes of files", changedFiles}});
}
