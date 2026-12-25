// What ft http sends, where redirects take it, and the calls it refuses before anything is sent.
#include "fakeServers.h"
#include "files.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	webReply plain(const std::string& body) {
		return {.headers = {{"Content-Type", "text/plain"}}, .body = body};
	}

	// Redirects /to?<url> there, and answers anything else with the Host and the login it was sent.
	webReply redirectOrEcho(const webRequest& request) {
		if(request.path == "/to") return {.status = 302, .headers = {{"Location", request.query}}};
		std::string login = request.header("Authorization");
		if(login.empty()) login = "none";
		return plain("host=" + request.header("Host") + " login=" + login);
	}

	// Its handler runs in a process of its own, so what it is asked goes into a file.
	fakeServer recording(const testCase& test) {
		return fakeServer::web([log = test.pathOf("asked")](const webRequest& request) {
			if(!files::append(log, request.method + " " + request.target + "\n")) return plain("cannot record");
			return plain("answer");
		});
	}

	void refusedBeforeSending(testCase& test) {
		const fakeServer site = recording(test);
		const std::string wrong = "--max-body takes a whole number, not '1k'";
		test.answers("a wrong --max-body is refused",
			test.ft({"http", "--method", "POST", "--data", "pay=1", "--max-body", "1k", site.url() + "/pay"}), 1,
			wrong);
		test.answers("with --compare too",
			test.ft({"http", "--compare", site.url(), "--max-body", "1k", site.url() + "/pay"}), 1, wrong);
		test.write("kept.txt", "the page\n");
		test.answers("the body of HEAD cannot be saved",
			test.ft({"http", "--method", "HEAD", "--save", "kept.txt", "--force", site.url()}), 1,
			"save keeps the body, and an answer to HEAD has none; use GET");
		test.same("so the file keeps its content", test.read("kept.txt"), "the page\n");
		test.answers("a Host header needs a value", test.ft({"http", "--headers", site.url()}, {.input = "Host:\n"}), 1,
			"header 'Host:' names no host");
		if(::getuid() != 0) {
			test.write("closed.txt", "read only\n", 0444);
			test.answers("a read-only file is not replaced",
				test.ft({"http", "--save", "closed.txt", "--force", site.url()}), 1, "read-only");
			test.same("and keeps its content", test.read("closed.txt"), "read only\n");
		}
		test.same("and nothing was sent", test.read("asked"), "");
	}

	void emptyHeaders(testCase& test) {
		const fakeServer site = fakeServer::web([](const webRequest& request) {
			std::string sent;
			for(const auto& [name, value] : request.headers) sent += name + "=[" + value + "]\n";
			return plain(sent);
		});
		const programAnswer run = test.ft({"http", "--headers", site.url()},
			{.input = "X-Empty:\nX-Full: 1\nOrigin: \nUser-Agent:\n"});
		for(const std::string header : {"x-empty=[]", "x-full=[1]", "origin=[]", "user-agent=[]"}) {
			test.check("the server is sent " + header, run.says(header), run.all());
		}
	}

	void portsOfPinnedHosts(testCase& test) {
		const fakeServer first = fakeServer::web(redirectOrEcho);
		const fakeServer second = fakeServer::web(redirectOrEcho);
		const std::string there = "http://foo.test:" + second.portText() + "/echo";
		for(const std::string& host : {"foo.test:" + first.portText(), std::string("foo.test")}) {
			test.answers("a redirect to another port of " + host + " names that port",
				test.ft({"http", "--host", host, first.url() + "/to?" + there}), 0,
				"host=foo.test:" + second.portText() + " ");
			test.answers("one within the port keeps " + host + " as it was given",
				test.ft({"http", "--host", host, first.url() + "/to?/echo"}), 0, "host=" + host + " ");
		}
	}

	void loginsOfRedirects(testCase& test) {
		const fakeServer site = fakeServer::web(redirectOrEcho);
		const fakeServer other = fakeServer::web(redirectOrEcho);
		const std::string start = "http://me:se%40cret@127.0.0.1:" + site.portText() + "/to?";
		// me:se@cret and you:pw
		const std::string mine = "login=Basic bWU6c2VAY3JldA==";
		const std::string yours = "login=Basic eW91OnB3";
		test.answers("a relative redirect keeps the login of the url", test.ft({"http", start + "/echo"}), 0, mine);
		test.answers("and so does a whole url of the same origin",
			test.ft({"http", start + site.url() + "/echo"}), 0, mine);
		test.answers("but not one that has a login of its own",
			test.ft({"http", start + "http://you:pw@127.0.0.1:" + site.portText() + "/echo"}), 0, yours);
		test.answers("another port is not sent it", test.ft({"http", start + other.url() + "/echo"}), 0, "login=none");
		test.answers("nor is another host",
			test.ft({"http", start + "http://localhost:" + site.portText() + "/echo"}), 0, "login=none");
	}

	void failedSave(testCase& test) {
		const fakeServer site = fakeServer::web([](const webRequest&) { return plain(std::string(1000000, 'n')); });
		test.write("kept.txt", "the only copy\n", 0640);
		test.makeLink("kept.txt", "link.txt");
		const programAnswer full = programAnswer::of({"/bin/sh", "-c", "trap '' XFSZ; ulimit -f 100; exec \"$0\" \"$@\"",
			builtPrograms::path("ft"), "http", "--save", "kept.txt", "--force", site.url()});
		test.answers("a body that does not fit is told", full, 1,
			"could not write the body to kept.txt: File too large");
		test.same("and the old file stays whole", test.read("kept.txt"), "the only copy\n");
		test.same("with nothing left beside it", Json(files::matching(".ft-*").size()), Json(std::size_t{0}));

		const programAnswer replaced = test.ft({"http", "--save", "link.txt", "--force", site.url()});
		const auto status = files::status("kept.txt");
		test.check("a body saved to a link replaces the file it leads to, which keeps its mode", replaced.exit == 0
			&& files::linkTarget("link.txt") == "kept.txt" && files::size("kept.txt") == 1000000
			&& status && (status->st_mode & 0777) == 0640, replaced.all());
		test.write("named.txt", "old\n");
		if(::link("named.txt", "other.txt") != 0) test.stop("cannot make a hard link");
		test.answers("it says that another name of the file keeps the old content",
			test.ft({"http", "--save", "named.txt", "--force", site.url()}), 0,
			"1 other name (hard links) of named.txt keeps the old content");
		test.makeLink("new.txt", "ahead.txt");
		const programAnswer ahead = test.ft({"http", "--save", "ahead.txt", site.url()});
		test.check("one saved to a link that leads to no file yet makes that file", ahead.exit == 0
			&& files::isLink("ahead.txt") && files::size("new.txt") == 1000000, ahead.all());
		test.answers("a device is written to", test.ft({"http", "--save", "/dev/null", "--force", site.url()}), 0,
			"saved to /dev/null");
	}

	const testGroup GROUP("data", {{"calls of http refused before sending", refusedBeforeSending},
		{"headers without a value", emptyHeaders}, {"the port of a pinned host", portsOfPinnedHosts},
		{"logins on a redirect", loginsOfRedirects}, {"a body saved over a file", failedSave}});
}
