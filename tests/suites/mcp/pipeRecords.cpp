// What the steps of ft_pipe hand on is data: values and raw, tab-separated records, never a sentence, heading, cap note
// or column title of a reply.
#include "basedCalls.h"
#include "fakeServers.h"
#include "files.h"
#include "regex.h"

#include <fcntl.h>
#include <unistd.h>

namespace {
	using basedCalls::callInBase;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	void directNumbers(testCase& test) {
		reply run = mcpSuite::callTool("ft_stats", Json::object({{"numbers", Json::list({46, 31, 12})}}));
		test.check("ft_stats takes numbers directly", !run.isError && regex::matches("~^sum\\s+89$~m", run.text)
			&& regex::matches("~^mean\\s+29\\.67$~m", run.text), run.text);
		std::string lines;
		for(int number = 1; number <= 40; number++) lines += std::to_string(number) + "\n";
		test.write("long.txt", lines);
		run = pipeInBase({step("show", {{"file", "long.txt"}}), step("stats", {{"pipe", "text"}, {"pattern", "^(\\d+)$"}})});
		test.check("ft_stats reads piped text, like | awk summing a column",
			!run.isError && regex::matches("~^sum\\s+820$~m", run.text)
			&& regex::matches("~^mean\\s+20\\.5$~m", run.text), run.text);
		run = callInBase("ft_tally", {{"files", Json::list({"long.txt"})}, {"pattern", "^(\\d)\\d?$"}, {"limit", 2}});
		test.check("ft_tally counts capture groups, most frequent first", !run.isError
			&& regex::matches("~^\\s+11  1$~m", run.text) && regex::matches("~^\\s+11  2$~m", run.text), run.text);
	}

	const Json LATENCY_GREP = step("grep", {{"pattern", "latency=\\d+ms"},
		{"files", Json::list({"latency.log"})}, {"only_matching", true}});
	const Json LATENCY_STATS = step("stats", {{"pattern", "latency=(\\d+)ms"}, {"stats", "count,sum"}});

	void writeLatencies(testCase& test) {
		std::string lines;
		for(int latency = 1; latency <= 150; latency++) lines += "GET /a latency=" + std::to_string(latency) + "ms\n";
		test.write("latency.log", lines);
	}

	void displayCaps(testCase& test) {
		writeLatencies(test);
		const Json piped = Json::object({{"pipe", "text"}});
		reply run = pipeInBase({LATENCY_GREP, LATENCY_STATS.with(piped)});
		test.check("a step that feeds another is not cut at its display cap, as grep | awk is not", !run.isError
			&& regex::matches("~^count\\s+150$~m", run.text) && regex::matches("~^sum\\s+11325$~m", run.text), run.text);
		run = pipeInBase({LATENCY_GREP.with(Json::object({{"limit", 5}})), LATENCY_STATS.with(piped)});
		test.check("a limit set on a feeding step still holds, like | head",
			!run.isError && regex::matches("~^count\\s+5$~m", run.text), run.text);
		test.check("a feeding step's cap note is shown in the reply, not handed on as data",
			run.says("note: steps[0] (grep): capped at 5 matches"), run.text);
		run = pipeInBase({LATENCY_GREP.with(Json::object({{"limit", 2}, {"as", "firstTwo"}}))});
		test.check("a step that ends its segment by saving still shows its cap note",
			!run.isError && run.says("note: steps[0] (grep): capped at 2 matches"), run.text);
		run = pipeInBase({LATENCY_GREP.with(Json::object({{"as", "latencies"}})),
			LATENCY_STATS.with(Json::object({{"from", "latencies"}, {"pipe", "text"}}))});
		test.check("a step saved with as keeps every match for the steps that read it",
			!run.isError && regex::matches("~^count\\s+150$~m", run.text), run.text);
		run = pipeInBase({step("show", {{"file", "latency.log"}}), LATENCY_GREP.with(piped)});
		test.check("the step that ends a pipe keeps its display cap",
			!run.isError && run.says("capped at 100 matches"), run.text);
	}

	void conditions(testCase& test) {
		writeLatencies(test);
		reply run = callInBase("ft_grep", {{"pattern", "latency=\\d+ms"}, {"files", Json::list({"latency.log"})},
			{"where", "latency=1\\d\\dms"}, {"where_not", "5ms"}, {"count", true}});
		test.check("ft_grep takes where and where_not as ft_tally does",
			!run.isError && run.says("latency.log: 46 matching lines")
			&& run.says("(where /latency=1\\d\\dms/, where not /5ms/)"), run.text);
		run = callInBase("ft_tally", {{"files", Json::list({"latency.log"})}, {"pattern", "latency= (\\d+)"}});
		test.check("ft_tally that finds no value shows the file's first lines to fit the pattern to",
			text::startsWith(run.text,
			"no values in 150 lines\nfirst lines of latency.log, to fit the pattern to:\n"
				"GET /a latency=1ms\nGET /a latency=2ms"),
			run.text);
	}

	void valuesOfGrep(testCase& test) {
		writeLatencies(test);
		test.write("status.log", "GET /a status=200\nGET /b status=200\nGET /c status=404\n");
		reply run = pipeInBase({step("grep", {{"pattern", "status="}, {"files", Json::list({"status.log", "latency.log"})},
			{"count", true}}),
			step("stats", {{"pipe", "text"}, {"stats", "sum"}})});
		test.check("grep count hands on the counts alone, so stats sums them",
			!run.isError && regex::matches("~^sum\\s+3$~m", run.text), run.text);
		run = pipeInBase({step("grep", {{"pattern", "status=\\d+"}, {"files", Json::list({"status.log"})},
			{"only_matching", true}}),
			step("tally", {{"pipe", "text"}})});
		test.check("grep hands on the matched text alone, so tally counts values, not path:line rows",
			!run.isError && regex::matches("~^\\s+2  status=200$~m", run.text) && run.says("2 distinct"), run.text);
	}

	// Pipes the source into the consumer, whose answer is to match; returns the answer.
	std::string checkPiped(testCase& test, const std::string& label, const Json& source, const Json& consumer,
		const std::string& expected) {
		const reply run = mcpSuite::callPipe(Json::list({source, consumer.with(Json::object({{"pipe", "text"}}))}));
		test.check(label, !run.isError && regex::matches(expected, run.text), run.text);
		return run.text;
	}

	void processRecords(testCase& test) {
		std::string text = checkPiped(test,
			"ft_ps tree hands on pid, parent, depth, age and command, so grep finds the root at depth 0",
			step("ps", {{"tree", true}}), step("grep", {{"pattern", "^\\d+\\t\\d+\\t0\\t\\d+\\t"}}), "~^1:\\d+\\t\\d+\\t0\\t~m");
		test.check("ft_ps tree hands on no heading", !text::contains(mcpSuite::lastStepText(text), "top process"), text);
		// Where the shell that started the tests has gone, as under nohup, the session has nothing else that runs.
		const startedProgram running = startedProgram::sleeper({"running"});
		checkPiped(test, "ft_ps mine hands on process records that stats can sum the memory of", step("ps", {{"mine", true}}),
			step("stats", {{"pattern", "^\\d+\\t\\d+\\t\\w\\t\\d+\\t\\d+\\t(\\d+)\\t"}, {"stats", "count,sum"}}),
			"~^count\\s+[1-9]\\d*$~m");
		text = checkPiped(test, "ft_mem hands on pid, resident bytes and command, so stats sums the bytes",
			step("mem", {{"limit", 3}}), step("stats", {{"pattern", "^\\d+\\t(\\d+)\\t"}, {"stats", "count,sum"}}),
			"~^sum\\s+\\d{6,}~m");
		test.check("ft_mem hands on no memory sentence or column titles",
			!text::contains(mcpSuite::lastStepText(text), "available") && !text::contains(text, "RESIDENT"), text);
	}

	void machineRecords(testCase& test) {
		checkPiped(test, "ft_limits hands on name, use, soft and hard limit", step("limits"),
			step("grep", {{"pattern", "^open files\\t\\d+\\t"}}), "~^1:open files\\t\\d+\\t\\S+\\t\\S+~m");
		checkPiped(test, "ft_env hands on NAME and value, masked", step("env", {{"pattern", "^PATH$"}}),
			step("grep", {{"pattern", "^PATH\\t/"}}), "~^1:PATH\\t/~m");
		checkPiped(test, "ft_sys hands on one fact per line", step("sys"), step("grep", {{"pattern", "^cpus\\t\\d+$"}}),
			"~^\\d+:cpus\\t\\d+$~m");
		checkPiped(test, "ft_whoami hands on one fact per line", step("whoami", {{"tools", Json::list({"php"})}}),
			step("grep", {{"pattern", "^umask\\t0\\d{3}$"}}), "~^\\d+:umask\\t0\\d{3}$~m");
		const reply run = mcpSuite::callPipe(Json::list({step("cron"),
			step("tally", {{"pipe", "text"}, {"pattern", "^[^\\t]*\\t[^\\t]+\\t([^\\t]+)\\t"}})}));
		test.check("ft_cron hands on next run, place, user, schedule and command, or stops the pipe when there is none",
			!run.isError
			&& (run.says("steps[0] (cron)") || regex::matches("~^\\s+\\d+  \\S+$~m", run.text)), run.text);
	}

	void daemonRecords(testCase& test) {
		fakeServer daemon = fakeServer::ofFolder(test.folder());
		const std::string commandLine = test.read("/proc/" + daemon.program().pidText() + "/cmdline");
		const std::string program = commandLine.substr(0, commandLine.find('\0'));
		checkPiped(test, "ft_service hands on the daemon's pid, age and command", step("service", {{"port", daemon.port()}}),
			step("tally", {{"pattern", "^\\d+\\t\\d+\\t(\\S+)"}}), "~^\\s+1  " + regex::quoted(program) + "~m");
	}

	void openFiles(testCase& test) {
		const std::string marker = "run-log-" + std::to_string(::getpid());
		test.write(marker + ".log", "booting\nstep one\nstep two\nready\n");
		const int log = ::open(test.pathOf(marker + ".log").c_str(), O_WRONLY | O_APPEND | O_CLOEXEC);
		const startedProgram holder = startedProgram::sleeper({marker}, {.descriptors = {{5, log}}});
		::close(log);
		const reply run = mcpSuite::callPipe(Json::list({step("ps", {{"pattern", marker}, {"detail", true}}),
			step("show", {{"pipe", "files"}, {"last", 2}})}));
		test.check("ft_ps detail into show with last reads the end of each open file, as its description shows",
			!run.isError && run.says("step two") && run.says("ready") && !run.says("booting"), run.text);
	}

	const testGroup GROUP("mcp", {{"numbers given and piped", directNumbers}, {"display caps in a pipe", displayCaps},
		{"where and first lines", conditions}, {"values of a search", valuesOfGrep}, {"records of processes", processRecords},
		{"records of the machine", machineRecords}, {"records of a daemon", daemonRecords},
		{"open files of a process", openFiles}});
}
