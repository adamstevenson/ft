// Programs that have left their parent in a sandbox: they are collected as they end, and none outlives the server.
#include "files.h"
#include "sandboxChecks.h"
#include "testEnvironment.h"

#include <chrono>

using sandboxChecks::serverIn;

namespace {
	// Far less than the time limit on what is left, and more than a busy machine needs.
	constexpr double SOON_SECONDS = 4;

	Json pythonCall(const testCase& test, const std::string& code) {
		return Json::object({{"command", "python3"}, {"args", Strings{"-c", code}},
			{"base", test.pathOf("home/project")}});
	}

	double secondsToEnd(mcpClient& server) {
		const auto start = std::chrono::steady_clock::now();
		server.server().closeInput();
		if(server.server().ending(SOON_SECONDS * 5).exit != 0) return -1;
		return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	}

	void stoppedDaemon(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		mcpClient server = serverIn(test);
		const mcpClient::reply answer = server.call("ft_exec", pythonCall(test, R"(import os, signal, time
reader, writer = os.pipe()
if os.fork() == 0:
	os.setsid()
	if os.fork() > 0: os._exit(0)
	os.write(writer, str(os.getpid()).encode())
	os.closerange(0, 100)
	time.sleep(60)
	os._exit(0)
daemon = int(os.read(reader, 20))
os.wait()
os.kill(daemon, signal.SIGTERM)
for look in range(500):
	try: os.kill(daemon, 0)
	except ProcessLookupError:
		print('its pid is gone')
		break
	time.sleep(0.01)
)"));
		test.check("a daemon that was stopped is gone", answer.says("its pid is gone"), answer.text);
	}

	void manyThatEnded(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		mcpClient server = serverIn(test);
		const mcpClient::reply answer = server.call("ft_exec", pythonCall(test, R"(import os
for number in range(1000):
	if os.fork() == 0:
		os.fork()
		os._exit(0)
	os.wait()
print('left')
)"));
		test.check("a thousand programs were left", answer.says("left"), answer.text);
		const double took = secondsToEnd(server);
		test.check("the server ends soon after them", took >= 0 && took < SOON_SECONDS, std::to_string(took));
	}

	void oneThatHandsItselfOn(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		mcpClient server = serverIn(test);
		const mcpClient::reply answer = server.call("ft_exec", pythonCall(test, R"(import os, time
if os.fork() == 0:
	os.setsid()
	os.closerange(0, 100)
	end = time.time() + 12
	while time.time() < end:
		if os.fork() > 0: os._exit(0)
		open('beat', 'w').close()
		time.sleep(0.002)
	os._exit(0)
os.wait()
while not os.path.exists('beat'): time.sleep(0.01)
print('it runs')
)"));
		test.check("a program goes on under a new pid every few milliseconds", answer.says("it runs"), answer.text);
		const double took = secondsToEnd(server);
		test.check("the server ends all the same", took >= 0 && took < SOON_SECONDS, std::to_string(took));
		files::removeFile(test.pathOf("home/project/beat"));
		const bool goesOn = waitFor([&]() { return files::exists(test.pathOf("home/project/beat")); }, 0.5);
		test.check("and the program with it", !goesOn);
		test.same("and its temporary folder is gone", files::names(test.pathOf("temporary")).value_or(Strings{"?"}),
			Strings{});
	}

	const testGroup GROUP("sandbox", {{"a stopped daemon", stoppedDaemon}, {"many programs that ended", manyThatEnded},
		{"a program that hands itself on", oneThatHandsItselfOn}});
}
