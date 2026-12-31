// What the other suites stand on: the servers, certificates, archives and programs of tests/support.
#include "accessLists.h"
#include "fail.h"
#include "fakeServers.h"
#include "files.h"
#include "mcpClient.h"
#include "testArchives.h"
#include "testCase.h"
#include "testCertificates.h"
#include "testEnvironment.h"

#include <csignal>
#include <sys/resource.h>
#include <unistd.h>

namespace {
	void startedPrograms(testCase& test) {
		startedProgram echo({"cat"}, {.isSpokenTo = true});
		echo.send("one\ntwo\nhalf");
		test.same("a program answers line by line", echo.line().value_or("none"), "one");
		echo.closeInput();
		test.same("and what is left of its output", echo.rest(), "two\nhalf");
		test.same("its exit code is told", echo.ending().exit, 0);

		startedProgram sleeping = startedProgram::sleeper({"a-marker"});
		const std::string words = test.read("/proc/" + sleeping.pidText() + "/cmdline");
		test.check("a sleeper runs with its words", text::contains(words, "a-marker"), words);
		test.same("a stopped one is ended by the signal", sleeping.stop().signal, SIGTERM);
		startedProgram stubborn({"/bin/sh", "-c", "trap '' TERM; echo ready; while :; do sleep 1; done"},
			{.isSpokenTo = true});
		stubborn.line();
		test.same("one that ignores it is killed", stubborn.stop().signal, SIGKILL);

		const startedProgram failing({"/bin/sh", "-c", "echo problem >&2"}, {.keepsErrors = true});
		test.check("its errors are kept", waitFor([&failing]() { return failing.errors() == "problem\n"; }));
		loopbackSocket socket;
		startedProgram holder({"/bin/sh", "-c", "readlink /proc/$$/fd/5"},
			{.isSpokenTo = true, .descriptors = {{5, socket.descriptor()}}});
		test.check("it gets an open socket", text::startsWith(holder.line().value_or(""), "socket:"));
	}

	std::string reasonOf(const std::function<void()>& work) {
		const std::optional<ftError> failure = failureOf(work);
		if(!failure) return "";
		return failure->message;
	}

	// The reason, in place of a wrong answer of ft.
	void whatTheSystemRefuses(testCase& test) {
		const loopbackSocket taken;
		const std::string second = reasonOf([&]() { loopbackSocket({.port = taken.port()}); });
		test.same("a port in use", second, "no socket on " + taken.place() + " for the test: Address already in use");

		startedProgram failing([]() -> int { fail("the work failed"); }, {.keepsErrors = true});
		test.same("work that fails ends the program", failing.ending().exit, 127);
		test.same("with the reason on stderr", failing.errors(), "the work failed\n");

		test.check("an archive in no folder", !testArchives::writeZip(test.pathOf("none/a.zip"), {{.name = "a"}}));
		const auto used = static_cast<rlim_t>(taken.descriptor() + 1);
		const struct rlimit few = {used, used};
		::setrlimit(RLIMIT_NOFILE, &few);
		const std::string third = reasonOf([]() { startedProgram({"true"}, {.isSpokenTo = true}); });
		const bool isTold = text::startsWith(third, "no ") && text::endsWith(third, "Too many open files");
		test.check("no file more", isTold, third);
	}

	void environments(testCase& test) {
		testEnvironment::set("FT_TEST_GONE", "x");
		const programAnswer answer = programAnswer::ofShell("echo \"$FT_TEST_NEW,$FT_TEST_GONE,$TMPDIR\"",
			{.environment = testEnvironment::with({{"FT_TEST_NEW", "a=b"}, {"FT_TEST_GONE", std::nullopt}})});
		test.same("a program gets the changed environment", answer.output, "a=b,," + files::temporaryFolder() + "\n");
		test.same("and runs in the test's folder", programAnswer::of({"pwd"}).output, test.folder() + "\n");
		test.same("a limit holds", programAnswer::ofShell("ulimit -v", {.addressSpaceKilobytes = 500000}).output,
			"500000\n");
		test.same("one on the time of a processor ends what never waits",
			programAnswer::ofShell("while :; do :; done", {.processorLimit = 1}).exit, 128 + SIGKILL);
		test.same("and leaves alone what only waits",
			programAnswer::of({"sleep", "1.5"}, {.processorLimit = 1}).exit, 0);
	}

	// The program that runs this test, for one test that lasts, with its temporary files in a folder of their own.
	startedProgram runnerIn(const std::string& folder) {
		return startedProgram({process::ownPath(), "--bin=" + builtPrograms::folder(), "mcp/a poll after a pause"},
			{.environment = testEnvironment::with({{"TMPDIR", folder}}), .keepsErrors = true});
	}

	void interruptedRun(testCase& test) {
		test.makeFolder("temporary");
		const std::string pattern = test.pathOf("temporary") + "/ft-test-*/tmp";
		for(const int signal : {SIGINT, SIGTERM}) {
			startedProgram runner = runnerIn(test.pathOf("temporary"));
			test.check("a test runs", waitFor([&]() { return !files::matching(pattern).empty(); }, 30));
			runner.signal(signal);
			test.same("a run asked to end does", runner.ending().signal, signal);
			test.same("and leaves no folder", files::names("temporary").value_or(Strings{"?"}), Strings{});
		}
	}

	// As in a script that starts the tests with & or with nohup.
	void ignoredSignals(testCase& test) {
		const programAnswer answer = programAnswer::of({"/bin/sh", "-c", "trap '' TERM INT HUP; exec \"$0\" \"$@\"",
			process::ownPath(), "--bin=" + builtPrograms::folder(), "defects/kill with grace that is enough"});
		test.same("a test ends its programs though the runner ignores the signals", answer.exit, 0);
	}

	// Else ft takes the session of whoever runs the tests for that of its caller.
	void ownSession(testCase& test) {
		test.same("a test leads its session", ::getsid(0), ::getpid());
		test.same("and its group, which ends with it", ::getpgrp(), ::getpid());
	}

	void unusableFolders(testCase& test) {
		test.makeFolder("with space");
		startedProgram spaced = runnerIn(test.pathOf("with space"));
		test.same("no test runs in a folder with a space", spaced.ending().exit, 1);
		test.check("and the reason is told", text::contains(spaced.errors(), "has a space in its path"),
			spaced.errors());
		startedProgram missing = runnerIn(test.pathOf("nowhere"));
		test.same("nor in one that is not there", missing.ending().exit, 1);
		test.check("with its reason", text::contains(missing.errors(), "No such file or directory"), missing.errors());
	}

	void measuredCalls(testCase& test) {
		mcpClient server;
		const auto runs = [&server](const std::string& code) {
			const Json arguments = Json::list({"-c", code});
			return server.measured("ft_exec", Json::object({{"command", "python3"}, {"args", arguments}})).second;
		};
		const double waiting = runs("import time; time.sleep(2)");
		test.check("a call that waits takes little of a processor", waiting < 1, std::to_string(waiting));
		const double working = runs("import time\nwhile time.process_time() < 1: pass");
		test.check("and one whose program works takes as much as it", working >= 0.9, std::to_string(working));
	}

	void servers(testCase& test) {
		const fakeServer web = fakeServer::web([](const webRequest& request) -> webReply {
			if(request.path == "/gone") return {.status = 404};
			return {.headers = {{"X-Port", std::to_string(request.port)}},
				.body = request.method + " " + request.query + " " + request.header("X-Given") + " " + request.body};
		});
		const programAnswer posted = programAnswer::of({"curl", "-si", "-H", "X-Given: yes", "-d", "sent",
			web.url() + "/a?b=1"});
		test.answers("a web server hands its handler the request", posted, 0, "POST b=1 yes sent");
		test.check("and gives its headers", posted.says("X-Port: " + web.portText()), posted.output);
		test.answers("and its status", programAnswer::of({"curl", "-si", web.url() + "/gone"}), 0, "404 Not Found");

		test.write("site/index.html", "<p>home</p>");
		const fakeServer site = fakeServer::ofFolder(test.pathOf("site"));
		test.answers("a folder is served", programAnswer::of({"curl", "-s", site.url() + "/"}), 0, "<p>home</p>");

		const testCertificate authority({.commonName = "test CA", .isAuthority = true});
		const testCertificate leaf({.commonName = "ft.test", .names = {"DNS:ft.test", "IP:127.0.0.1"},
			.issuer = &authority});
		test.write("leaf.pem", leaf.withKey(authority.certificate()));
		test.write("authority.pem", authority.certificate());
		const fakeServer secure = fakeServer::web([](const webRequest&) -> webReply { return {.body = "secret"}; },
			test.pathOf("leaf.pem"));
		test.answers("a TLS server is trusted through its authority",
			programAnswer::of({"curl", "-s", "--cacert", "authority.pem", secure.url() + "/"}), 0, "secret");

		const fakeDnsServer names;
		test.answers("a DNS server answers through an alias",
			test.ft({"dns", "--server", names.place(), "www.ft.test"}), 0, "127.0.0.7");
		test.answers("and knows no other name", test.ft({"dns", "--server", names.place(), "nothing.test"}), 2,
			"nothing.test");
	}

	void archives(testCase& test) {
		testArchives::writeZip(test.pathOf("a.zip"), {{.name = "in/", .mode = S_IFDIR | 0755},
			{.name = "in/run.sh", .content = "echo\n", .mode = S_IFREG | 0755},
			{.name = "link", .content = "in", .mode = S_IFLNK | 0777}});
		const programAnswer zip = test.ft({"archive", "list", "a.zip"});
		test.answers("a zip holds its members", zip, 0, "in/run.sh");
		test.check("a link among them", zip.says("link"), zip.output);
		const std::string member = testArchives::tarBlocks({.name = "b.txt", .content = "content\n"});
		test.write("a.tar", member + testArchives::tarEnd());
		test.answers("a tar made by hand is read by tar", programAnswer::of({"tar", "-xOf", "a.tar", "b.txt"}), 0,
			"content\n");
		test.write("a.gz", testArchives::gzip("packed\n"));
		test.answers("gzip reads what was packed", programAnswer::of({"gzip", "-dc", "a.gz"}), 0, "packed\n");
	}

	void accessControl(testCase& test) {
		test.write("listed.txt", "x");
		const std::string list = accessLists::letting(65534, accessLists::READ);
		if(!accessLists::give(test.pathOf("listed.txt"), list)) return;
		test.same("a list given is read back", accessLists::of(test.pathOf("listed.txt")), list);
	}

	const testGroup GROUP("testLibrary", {{"started programs", startedPrograms},
		{"what the system refuses", whatTheSystemRefuses}, {"environments", environments},
		{"an interrupted run", interruptedRun}, {"a run with ignored signals", ignoredSignals},
		{"a test has a session of its own", ownSession}, {"unusable temporary folders", unusableFolders},
		{"measured calls", measuredCalls}, {"servers", servers},
		{"archives", archives}, {"access lists", accessControl}});
}
