// Records of ft that did not come whole, and an ft that cannot be started: the server says so and why.
#include "files.h"
#include "ftReport.h"
#include "mcpClient.h"
#include "process.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <csignal>
#include <sys/resource.h>
#include <unistd.h>

namespace {
	const Json SHOW = Json::object({{"file", "two.txt"}});

	void cutRecords(testCase& test) {
		// More than the 64 KB that are written at once.
		test.write("long.txt", text::repeat("a line of text\n", 10000));
		const std::string printed = test.ft({"--raw-records", "grep", "--limit", "10000", "line", "long.txt"}).output;
		const Json whole = ftReport::readRawRecord(printed);
		const std::string output = whole["output"].text();
		const std::string data = whole["data"].text();
		test.check("a whole record is read", whole.isObject() && text::contains(output, "\n1:a line of text")
			&& text::contains(data, "a line of text\n"), printed.substr(0, 300));
		test.check("with every byte in its output or its data", text::endsWith(printed, "\n" + output + data));

		const std::size_t textsStart = printed.find('\n') + 1;
		const std::vector<std::pair<std::string, std::size_t>> cuts = {{"its last byte", printed.size() - 1},
			{"most of its data", textsStart + output.size() + 1}, {"all of its data", textsStart + output.size()},
			{"some of its output", textsStart + output.size() / 2}, {"both", textsStart}};
		for(const auto& [missing, length] : cuts) {
			test.check("a record without " + missing + " is none",
				ftReport::readRawRecord(printed.substr(0, length)).isNull());
		}
		test.check("nor is one with more after it", ftReport::readRawRecord(printed + "x").isNull());
		for(const char* sizes : {R"({"output":-1,"data":1})", R"({"output":"0","data":"0"})", R"({"exit":0})"}) {
			test.check(std::string("nor is ") + sizes, ftReport::readRawRecord(std::string(sizes) + "\n").isNull());
		}
	}

	startOptions servedBy(const std::string& program) {
		return {.environment = testEnvironment::with({{"FTMCP_FT_BINARY", program}})};
	}

	// It prints its record, then dies before it has ended.
	void killedProgram(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		const std::string ft = text::shellQuoted(builtPrograms::path("ft"));
		test.write("ft", "#!/bin/sh\n[ \"$1\" = --records ] || exec " + ft + " \"$@\"\n" + ft + " \"$@\"\n"
			"echo 'last words' >&2\nkill -9 $$\n", 0755);
		const mcpClient::reply killed = mcpClient::callAlone("ft_show", SHOW, servedBy(test.pathOf("ft")));
		test.check("an ft that was killed gives no answer", killed.isError && !killed.says("2:two"), killed.text);
		test.check("but the signal", killed.says("ft was killed by SIGKILL, often out of memory"), killed.text);
		test.check("and what it said on stderr", killed.says("last words"), killed.text);
	}

	// The copy of the server that answers its call; 0 for none.
	pid_t copyOf(const mcpClient& server) {
		const std::string threads = "/proc/" + std::to_string(server.pid()) + "/task";
		for(const std::string& thread : files::names(threads).value_or(Strings())) {
			const std::string children = files::read(threads + "/" + thread + "/children").value_or("");
			if(!children.empty()) return static_cast<pid_t>(text::toInteger(children.substr(0, children.find(' '))));
		}
		return 0;
	}

	void killedCopy(testCase& test) {
		if(!files::exists("/proc/self/task/" + std::to_string(::getpid()) + "/children")) return;
		test.write("two.txt", "one\ntwo\n");
		mcpClient server;
		// The copy that lists the tools has ended once this is answered.
		server.call("ft_show", SHOW);
		server.ask("ft_wait", Json::object({{"file", "never.txt"}, {"timeout", 50}}));
		pid_t copy = 0;
		if(!waitFor([&]() { return (copy = copyOf(server)) > 0; }, 30)) test.stop("no copy of the server is found");
		if(::kill(copy, SIGKILL) != 0) test.stop("the copy cannot be killed");
		const mcpClient::reply killed = server.answer();
		test.check("a copy of the server that was killed is named with its signal",
			killed.isError && killed.says("ft was killed by SIGKILL"), killed.text);
		const mcpClient::reply next = server.call("ft_show", SHOW);
		test.check("and the next call is answered", !next.isError && next.says("2:two"), next.text);
	}

	void missingProgram(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		test.makeLink(builtPrograms::path("ft"), "ft");
		const std::string path = test.pathOf("ft");
		mcpClient server(servedBy(path));
		const mcpClient::reply before = server.call("ft_show", SHOW);
		test.check("a server uses the ft it is given", !before.isError && before.says("2:two"), before.text);
		if(!files::removeFile(path)) test.stop("the link cannot be removed");
		const mcpClient::reply refused = server.call("ft_show", SHOW);
		test.check("an ft that is gone is refused with the reason",
			refused.isError && refused.says("cannot start ft: no program " + path), refused.text);
	}

	void processLimit([[maybe_unused]] testCase& test) {
#ifdef __linux__
		// The limit does not hold for root.
		if(::geteuid() == 0) return;
		struct rlimit limit = {};
		if(::getrlimit(RLIMIT_NPROC, &limit) != 0) test.stop("the limit of processes cannot be read");
		const struct rlimit one = {1, limit.rlim_max};
		if(::setrlimit(RLIMIT_NPROC, &one) != 0) test.stop("the limit of processes cannot be set");
		const process::result copy = process::runCopy([]() { return 0; }, "");
		const std::string reason = files::lastProblem();
		if(::setrlimit(RLIMIT_NPROC, &limit) != 0) test.stop("the limit of processes cannot be set back");
		test.check("no copy is started at the limit of processes", !copy.started);
		test.same("for this reason", reason, "Resource temporarily unavailable");

		test.write("two.txt", "one\ntwo\n");
		mcpClient server;
		// The server has its threads by then.
		server.call("ft_show", SHOW);
		// A sandbox may refuse a look at the limits of another process, or a change of them.
		if(::prlimit(server.pid(), RLIMIT_NPROC, nullptr, &limit) != 0) return;
		limit.rlim_cur = 1;
		if(::prlimit(server.pid(), RLIMIT_NPROC, &limit, nullptr) != 0) return;
		const mcpClient::reply refused = server.call("ft_show", SHOW);
		test.check("a server at the limit of processes says why it cannot answer",
			refused.isError && refused.says("cannot start ft: Resource temporarily unavailable"), refused.text);
#endif
	}

	const testGroup GROUP("support", {{"records that were cut", cutRecords}, {"an ft that was killed", killedProgram},
		{"a copy of the server that was killed", killedCopy}, {"an ft that is gone", missingProgram},
		{"a server at the limit of processes", processLimit}});
}
