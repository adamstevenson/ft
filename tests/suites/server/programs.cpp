// Which program a call runs, those it refuses, what keeps one from starting, and the processes ft_kill would reach.
#include "files.h"
#include "process.h"
#include "serverChecks.h"
#include "testEnvironment.h"

using serverChecks::atHome;
using serverChecks::programCall;

namespace {
	std::string writeProject(testCase& test) {
		for(const std::string& path : Strings{"project/bin/node", "project/my bin/node", "project/bin/php"}) {
			test.write(path, "#!/bin/sh\necho \"own node $*\"\n", 0755);
		}
		return test.pathOf("project");
	}

	void inTheProject(testCase& test) {
		const Json base = Json::object({{"base", writeProject(test)}});
		mcpClient server(atHome(test));
		const std::vector<std::pair<std::string, Strings>> commands = {{"bin/node", Strings{"a"}},
			{"my bin/node", Strings{"a"}}, {"bin/node a", Strings{}}};
		for(const auto& [command, words] : commands) {
			const mcpClient::reply answer = server.call("ft_exec", programCall(command, words).with(base));
			test.check(command + " is looked for in base", answer.says("own node a"), answer.text);
		}
		test.same("a program that is not there is said to be not there",
			server.call("ft_exec", Json::object({{"command", "none/node"}}).with(base)).text,
			"ft_exec: " + test.pathOf("project/none/node") + " is not there or cannot be run");
		const mcpClient::reply own = server.call("ft_exec", programCall("bin/php", {"-v"}).with(base));
		test.check("a project's own php runs, not the one on PATH", own.says("own node -v"), own.text);
	}

	void inTheBackground(testCase& test) {
		const Json start = Json::object({{"action", "start"}});
		const std::string project = writeProject(test);
		mcpClient server(atHome(test));
		const mcpClient::reply own = server.call("ft_job",
			start.with(programCall("bin/php", {"-v"})).with(Json::object({{"base", project}})));
		test.check("in the background too", own.says("own node -v"), own.text);
		const mcpClient::reply none = server.call("ft_job", start.with(Json::object({{"command", "/no/such/php"}})));
		test.check("and one that is not there starts nothing", none.says("/no/such/php is not there"), none.text);
		if(process::find("php").empty()) return;
		const mcpClient::reply alone = server.call("ft_job", start.with(programCall("php", {"-r", "echo 6 * 7;"})));
		test.check("php alone is the one on PATH", alone.says("42"), alone.text);
	}

	void curlFormats(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		const std::string url = "file://" + test.pathOf("two.txt");
		mcpClient server(atHome(test));
		const std::vector<std::pair<std::string, std::string>> formats = {{"-w", "%output{written.txt}x"}, {"-sw", "@format"},
			{"--write-out", "%{http_code}%output{>>written.txt}"}};
		for(const auto& [option, format] : formats) {
			const mcpClient::reply answer = server.call("ft_exec", programCall("curl", {option, format, url}));
			test.check("curl " + option + " " + format + " is refused", answer.says("writes a file"), answer.text);
		}
		const mcpClient::reply printed = server.call("ft_exec", programCall("curl", {"-sw", "took %{size_download}", url}));
		test.check("a format that only prints is not", printed.says("took " + std::to_string(files::size("two.txt"))),
			printed.text);
	}

	// A server that can write no file past ten kilobytes.
	mcpClient crampedServer(const testCase& test) {
		return mcpClient({"sh", "-c", "ulimit -f 20; exec \"$0\"", builtPrograms::path("ft-mcp")},
			atHome(test));
	}

	void noPlaceForInput(testCase& test) {
		mcpClient homeless(atHome(test, {{"TMPDIR", test.pathOf("nosuch")}}));
		test.same("a program whose stdin has no place is not started, and why is said",
			homeless.call("ft_exec", Json::object({{"command", "date"}})).text, "ft_exec: could not start "
				+ process::find("date") + ", as the file for its stdin could not be written: No such file or directory");
		mcpClient cramped = crampedServer(test);
		const mcpClient::reply sorted = cramped.call("ft_exec",
			Json::object({{"command", "sort"}, {"stdin", text::repeat("line\n", 60000)}}));
		test.check("nor one whose stdin did not fit", sorted.says("its stdin could not be written: File too large"),
			sorted.text);
	}

	void noPlaceForPipedText(testCase& test) {
		if(process::find("php").empty()) return;
		mcpClient cramped = crampedServer(test);
		const mcpClient::reply piped = cramped.call("ft_pipe", Json::object({{"steps", Json::list({
			Json::object({{"tool", "run"}, {"code", R"(echo str_repeat("line\n", 60000);)"}}),
			Json::object({{"tool", "grep"}, {"pipe", "text"}, {"pattern", "line"}})})}}));
		test.check("nor a step whose piped text did not", piped.says("temporary file for the piped text: File too large"),
			piped.text);
	}

	// Dry runs only. A pattern also reaches what other tests of the session run, so the seconds are this test's own.
	void processesReached(testCase& test) {
		const std::string seconds = "30." + std::to_string(::getpid());
		const startedProgram sleeping({"sleep", seconds});
		const std::string commandLine = "/proc/" + sleeping.pidText() + "/cmdline";
		waitFor([&]() { return text::startsWith(test.read(commandLine), "sleep"); });
		const std::string pid = "pid " + sleeping.pidText();
		mcpClient server(atHome(test));
		const mcpClient::reply twice = server.call("ft_kill",
			Json::object({{"pids", Json::list({sleeping.pid(), sleeping.pid()})}, {"dry", true}}));
		test.check("a pid given twice is one process", text::countOf(twice.text, pid) == 1, twice.text);
		test.makeLink(test.folder(), "linked");
		const mcpClient::reply linked = server.call("ft_kill",
			Json::object({{"pattern", "^sleep " + seconds + "$"}, {"dry", true}, {"base", test.pathOf("linked")}}));
		test.check("a pattern reaches the processes of a linked folder", linked.says(pid), linked.text);
	}

	const testGroup GROUP("server", {{"programs of a project", inTheProject},
		{"programs in the background", inTheBackground}, {"formats of curl", curlFormats},
		{"no place for a program's stdin", noPlaceForInput}, {"no place for a piped text", noPlaceForPipedText},
		{"processes ft_kill reaches", processesReached}});
}
