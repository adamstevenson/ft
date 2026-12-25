// ft-mcp --sandbox: its options, what its tools say inside, and what it leaves when it ends.
#include "files.h"
#include "sandboxChecks.h"
#include "settingsFile.h"
#include "testEnvironment.h"

#include <csignal>
#ifdef __linux__
#include <cerrno>
#include <cstddef>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#endif

using sandboxChecks::serverIn;
using sandboxChecks::shellCall;

namespace {
	const std::string INITIALIZE = "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"initialize\"}\n";

	void refusedOptions(testCase& test) {
		const std::string project = sandboxChecks::makeProject(test);
		const std::vector<std::pair<Strings, std::string>> calls = {
			{{"--sandbx"}, "there is no option '--sandbx'"},
			{{"--network"}, "--network goes with --sandbox"},
			{{"--sandbox", project, "extra"}, "there is no option 'extra'"},
			{{"--sandbox", project, "--read"}, "--read needs a path"},
			{{"--sandbox", project, "--write", "--network"}, "--write needs a path"},
			{{"--sandbox", project, "--read", "missing"}, "--read missing: No such file"},
			{{"--sandbox", "missing"}, "--sandbox missing: No such file"},
			{{"--sandbox", ""}, "--sandbox has an empty path after it"},
			{{"--sandbox", project, "--write", ""}, "--write has an empty path after it"}};
		for(const auto& [options, words] : calls) {
			Strings command = options;
			command.insert(command.begin(), builtPrograms::path("ft-mcp"));
			const programAnswer answer = programAnswer::of(command, {.input = INITIALIZE});
			const std::string label = text::join(" ", options);
			test.check(label + " does not start", answer.exit == 1 && answer.complains(words), answer.all());
			test.check(label + " is said to the client",
				text::contains(answer.json()["error"]["message"].text(), words), answer.output);
		}
	}

#ifdef __linux__
	// From here on this process finds a kernel that has no Landlock.
	bool forgetLandlock() {
		constexpr unsigned CREATE_RULES = 444;
		struct sock_filter steps[] = {
			BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
			BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, CREATE_RULES, 0, 1),
			BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS),
			BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
		};
		const struct sock_fprog filter = {sizeof(steps) / sizeof(steps[0]), steps};
		return ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0
			&& ::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter) == 0;
	}

	void withoutLandlock(testCase& test) {
		const std::string project = sandboxChecks::makeProject(test);
		startedProgram server([&]() {
			if(forgetLandlock()) process::become(builtPrograms::path("ft-mcp"), {"--sandbox", project});
			return 0;
		}, {.isSpokenTo = true});
		server.send(INITIALIZE);
		const std::string answer = server.line().value_or("");
		test.check("without Landlock the client is told why there is no server",
			text::contains(answer, "does not start: this kernel has no Landlock"), answer);
		test.same("and the server ends", server.ending().exit, 1);
	}

	const testGroup LINUX_ONLY("sandbox", {{"a kernel without Landlock", withoutLandlock}});
#endif

	void toolsAndWords(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		mcpClient closed = serverIn(test);
		const std::string words = closed.request("initialize", Json::object())["result"]["instructions"].text();
		test.check("the instructions begin with the sandbox",
			text::startsWith(words, "You are in a sandbox: only " + test.pathOf("home/project")), words);
		test.check("and name what is not there", text::contains(words, "no network and no ft_http"), words);
		const Strings tools = closed.toolNames();
		for(const char* tool : {"ft_http", "ft_dns", "ft_tls", "ft_reach"}) {
			test.check(std::string(tool) + " is not served without the network", !text::isOneOf(tool, tools));
		}
		mcpClient open = serverIn(test, {"--network"});
		test.check("ft_http is served with it", text::isOneOf("ft_http", open.toolNames()));
	}

	void refusalsInWords(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		mcpClient server = serverIn(test);
		const std::string home = test.pathOf("home");
		const auto says = [&](const std::string& tool, const Json& arguments, const std::string& words) {
			const mcpClient::reply answer = server.call(tool, arguments);
			test.check(tool + " says " + words, answer.says(words), answer.text);
		};
		says("ft_write", Json::object({{"file", home + "/new.txt"}, {"content", "x"}}), "Permission denied");
		says("ft_show", Json::object({{"file", home + "/secret"}}), "cannot read");
		says("ft_ls", Json::object({{"paths", Strings{home}}}), "cannot read directory");
		const startedProgram outside = startedProgram::sleeper({"outside"});
		if(sandbox::gaps().empty()) {
			says("ft_kill", Json::object({{"pids", Strings{outside.pidText()}}}), "permission denied");
		}
		says("ft_env", Json::object({{"pid", outside.pidText()}}), "Permission denied");
		says("ft_exec", Json::object({{"command", "curl"}, {"args", Strings{"-sS", "http://127.0.0.1:1/"}},
			{"base", home + "/project"}}), "exit 7");
		says("ft_tmp", Json::object({{"action", "new"}}), test.pathOf("temporary"));
		says("ft_write", Json::object({{"file", home + "/project/new.txt"}, {"content", "x\n"}}), "created");
	}

	// As some services start their programs. The home folder is then the one of the account, not the current folder.
	void withoutHome(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		testEnvironment::unset("HOME");
		const auto started = [&](const std::string& folder) {
			return programAnswer::of({builtPrograms::path("ft-mcp"), "--sandbox", folder},
				{.input = INITIALIZE, .folder = project});
		};
		const programAnswer inProject = started(project);
		test.check("without HOME a server starts in the project one stands in", inProject.json().has("result"),
			inProject.all());
		const std::string home = settingsFile::expanded("~/");
		if(files::resolved(home).value_or("/") == "/") return;
		test.answers("and not in the home folder of the account", started(home), 1, "holds your home folder");
	}

	void projectWork(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		test.write("home/.gitconfig", "[user]\n\tname = Someone\n\temail = someone@example.com\n");
		mcpClient server = serverIn(test);
		const std::string steps = "git init -q && echo x > file && git add file && git commit -qm first "
			"&& git log --format=%an";
		const mcpClient::reply committed = server.call("ft_exec", shellCall(test, steps));
		test.check("git commits under the user's name", committed.says("Someone"), committed.text);
		const mcpClient::reply cached = server.call("ft_exec", shellCall(test, "echo $XDG_CACHE_HOME $TMPDIR"));
		test.check("programs have a cache and a temporary folder inside",
			text::countOf(cached.text, test.pathOf("temporary") + "/ft-sandbox-") == 2, cached.text);
		if(process::find("cc").empty()) return;
		const mcpClient::reply compiled = server.call("ft_exec",
			shellCall(test, "echo 'int main() { return 0; }' > a.c && cc a.c -o a && ./a && echo it runs"));
		test.check("a compiler works", compiled.says("it runs"), compiled.text);
	}

	void keptCache(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		test.makeFolder("home/.cache");
		testEnvironment::unset("XDG_CACHE_HOME");
		mcpClient server = serverIn(test, {"--write", "~/.cache"});
		const mcpClient::reply answer = server.call("ft_exec",
			shellCall(test, "echo $XDG_CACHE_HOME; echo x > ~/.cache/x"));
		test.check("a cache that is let in is used", text::endsWith(answer.text, test.pathOf("home/.cache")),
			answer.text);
		test.same("and written", test.read("home/.cache/x"), "x\n");
	}

	// Two programs that have left the call, their session and their parent, and folders that are closed to their owner.
	const std::string LEAVING = "setsid sh -c 'sleep 60 & echo $! > left; exec sleep 60' > /dev/null 2>&1 & "
		"echo $! > leader; mkdir -p $TMPDIR/a/b; touch $TMPDIR/a/b/c; chmod 500 $TMPDIR/a/b; chmod 0 $TMPDIR/a; "
		"while [ ! -s left ]; do sleep 0.01; done; echo ready";

	bool isGone(const testCase& test, const std::string& pidFile) {
		const pid_t pid = static_cast<pid_t>(text::toInteger(test.read("home/project/" + pidFile)));
		return pid > 1 && ::kill(pid, 0) != 0;
	}

	void endings(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::vector<std::pair<std::string, int>> ways = {{"a closed stdin", 0}, {"SIGTERM", SIGTERM},
			{"SIGINT", SIGINT}};
		for(const auto& [way, signal] : ways) {
			mcpClient server = serverIn(test);
			const mcpClient::reply ready = server.call("ft_exec", shellCall(test, LEAVING));
			test.check("programs are left before " + way, ready.says("ready") && !isGone(test, "left"), ready.text);
			int exit = 0;
			if(signal == 0) {
				server.server().closeInput();
			} else {
				server.server().signal(signal);
				exit = 128 + signal;
			}
			test.same(way + " ends the server", server.server().ending().exit, exit);
			test.check("and every program it left", isGone(test, "left") && isGone(test, "leader"));
			test.same("and removes its temporary folder", files::names(test.pathOf("temporary")).value_or(Strings{"?"}),
				Strings{});
		}
	}

	void killedServer(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string temporary = test.pathOf("temporary");
		mcpClient killed = serverIn(test);
		killed.call("ft_ls", Json::object({{"paths", Strings{"."}}}));
		killed.server().signal(SIGKILL);
		killed.server().ending();
		const Strings left = files::names(temporary).value_or(Strings{});
		test.same("a killed server leaves its folder", left.size(), 1);
		if(left.empty()) return;
		mcpClient running = serverIn(test);
		running.call("ft_ls", Json::object({{"paths", Strings{"."}}}));
		const Strings both = files::names(temporary).value_or(Strings{});
		for(const std::string& name : both) test.setTime("temporary/" + name, 1000);
		mcpClient next = serverIn(test);
		next.call("ft_ls", Json::object({{"paths", Strings{"."}}}));
		const Strings now = files::names(temporary).value_or(Strings{});
		test.check("the next one removes it", !text::isOneOf(left[0], now), text::join(" ", now));
		test.same("and leaves that of a server that runs", now.size(), 2);
	}

	void jobs(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		mcpClient server = serverIn(test);
		const std::string code = "import os, time; open('job', 'w').write(str(os.getpid())); time.sleep(60)";
		const mcpClient::reply started = server.call("ft_job", Json::object({{"action", "start"},
			{"command", "python3"}, {"args", Strings{"-c", code}}, {"base", test.pathOf("home/project")}}));
		const bool runs = waitFor([&]() { return !test.read("home/project/job").empty(); });
		test.check("a job runs in the sandbox", runs && !isGone(test, "job"), started.text);
		server.server().closeInput();
		test.same("the server ends", server.server().ending().exit, 0);
		test.check("and its jobs with it", isGone(test, "job"));
	}

	const testGroup GROUP("sandbox", {{"options of the server", refusedOptions},
		{"tools and instructions", toolsAndWords}, {"refusals in words", refusalsInWords},
		{"a server without HOME", withoutHome}, {"git and a compiler", projectWork}, {"a cache let in", keptCache},
		{"how a server ends", endings}, {"a killed server", killedServer}, {"jobs", jobs}});
}
