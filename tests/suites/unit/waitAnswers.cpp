// What ft wait says of a URL that redirects and of a file whose reading fails.
#include "fakeServers.h"
#include "files.h"
#include "testCase.h"

#include <fcntl.h>
#include <unistd.h>

namespace {
	webReply redirecting(const webRequest& request) {
		if(request.path == "/ok") return {.body = "the page"};
		if(request.path == "/broken") return {.status = 500};
		return {.status = 302, .headers = {{"Location", request.query}}, .body = "moved"};
	}

	void redirects(testCase& test) {
		const fakeServer site = fakeServer::web(redirecting);
		const auto waitingFor = [&](const std::string& target, const Strings& more) {
			Strings command = {"wait", "--timeout", "1", "--http", site.url() + target};
			command.insert(command.end(), more.begin(), more.end());
			return test.ft(command);
		};
		test.answers("wait is met by the status of the URL itself", waitingFor("/to?/ok", {"--status", "302"}), 0,
			"answered with status 302");
		test.answers("and by that of the page it leads to", waitingFor("/to?/ok", {"--status", "200"}), 0,
			"answered with status 200");
		const programAnswer page = waitingFor("/to?/ok", {});
		test.check("without a status the page it leads to is shown", page.exit == 0 && page.says("status 200")
			&& page.says("the page"), page.all());
		const std::string silent = "http://127.0.0.1:" + std::to_string(loopbackSocket::unusedPort()) + "/";
		test.answers("a URL answers though what it leads to does not", waitingFor("/to?" + silent, {}), 0,
			"answered with status 302");
		test.answers("or fails", waitingFor("/to?/broken", {}), 0, "answered with status 302");
		test.answers("a status that no answer had is not met", waitingFor("/to?/ok", {"--status", "404"}), 2,
			"last: status 200");
	}

	// A file whose every read fails on most machines: the loopback device has no speed.
	const std::string UNREADABLE = "/sys/class/net/lo/speed";

	bool failsToRead() {
		return files::isReadable(UNREADABLE) && !files::read(UNREADABLE);
	}

	void failedReads(testCase& test) {
		if(!failsToRead()) return;
		const std::string reason = UNREADABLE + ", which cannot be read: Invalid argument";
		test.answers("wait does not take a line it failed to read for one that is not there",
			test.ft({"wait", "--in", UNREADABLE, "--line", "1", "--from-start", "--timeout", "0"}), 2, reason);
		test.answers("nor with --file",
			test.ft({"wait", "--file", UNREADABLE, "--line", "1", "--timeout", "0"}), 2, reason);
	}

	const testGroup GROUP("unit", {{"wait on a redirect", redirects}, {"wait on a file that fails", failedReads}});
}
