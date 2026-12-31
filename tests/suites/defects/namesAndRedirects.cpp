// The names ft http asks for, with letters outside ASCII or pinned by host, and what is kept on the way to the next url.
#include "fakeServers.h"
#include "httpClient.h"
#include "testCase.h"

namespace {
	const std::string LOGIN = "Basic OnRva2Vu";

	// What follows "no response", as the words before it repeat the call.
	std::string reasonIn(const programAnswer& answer) {
		const std::size_t at = answer.output.find("no response");
		if(at == text::npos) return "";
		return answer.output.substr(at);
	}

	void foreignNames(testCase& test) {
		const programAnswer plain = test.ft({"http", "http://münchen.invalid/a?b=ü"});
		test.check("a host with letters outside ASCII is asked for by its xn-- name", plain.exit == 2
			&& plain.says("xn--mnchen-3ya.invalid") && !plain.says("curl error 3:"), plain.all());
		test.check("and shown as it was written", text::startsWith(plain.output, "GET http://münchen.invalid/a?b=ü → ")
			&& plain.says("the host name münchen.invalid did not resolve"), plain.all());
		const programAnswer whole = test.ft({"http", "http://me:pass@bücher.münchen.invalid:8080/"});
		test.check("so is one with a login and a port", whole.says("xn--bcher-kva.xn--mnchen-3ya.invalid")
			&& whole.says("the host name bücher.münchen.invalid did not resolve"), whole.all());
		const programAnswer pinned = test.ft({"http", "--host", "münchen.test", "http://bücher.invalid/"});
		test.check("host takes such a name too", pinned.exit == 2
			&& pinned.says("the host name bücher.invalid did not resolve"), pinned.all());
		const programAnswer capital = test.ft({"http", "http://MÜNCHEN.invalid/"});
		test.check("one that has no xn-- name is refused with the reason", capital.exit == 2
			&& capital.says("the host name MÜNCHEN.invalid has no xn-- form"), capital.all());
	}

	void blamedName(testCase& test) {
		const programAnswer pinned = test.ft({"http", "--host", "dev.test", "http://no-such-host.invalid/"});
		const std::string reason = reasonIn(pinned);
		test.check("with host the url's own name is the one that did not resolve", pinned.exit == 2
			&& text::contains(reason, "the host name no-such-host.invalid did not resolve (curl error 6: "), pinned.all());
		test.check("and host is not blamed", !text::contains(reason, "dev.test"), pinned.all());
	}

	void links(testCase& test) {
		const std::string page = "http://site.test/list";
		test.same("a whole link with a space is taken",
			httpClient::linkedUrl("http://site.test/a b?c=d e", page), "http://site.test/a%20b?c=d+e");
		test.same("as one without its host is", httpClient::linkedUrl("/a b", page), "http://site.test/a%20b");
		test.same("a link that is no url stays as it is", httpClient::linkedUrl("http://a b/", page), "http://a b/");
		test.same("a login without a user goes on within the origin",
			httpClient::linkedUrl("http://site.test/next", "http://:token@site.test/list"), "http://:token@site.test/next");
		test.same("not to another", httpClient::linkedUrl("http://other.test/next", "http://:token@site.test/list"),
			"http://other.test/next");
		test.same("nor in place of the link's own", httpClient::linkedUrl("http://:own@site.test/next",
			"http://me:pass@site.test/list"), "http://:own@site.test/next");
		test.same("a host is the same by both of its names", httpClient::linkedUrl("http://münchen.test/next",
			"http://me:pass@xn--mnchen-3ya.test/list"), "http://me:pass@münchen.test/next");
	}

	void pinnedForeignName(testCase& test) {
		const fakeServer site = fakeServer::web([](const webRequest& request) -> webReply {
			const std::string own = "http://münchen.test:" + std::to_string(request.port);
			if(request.path == "/whole") return {.status = 302, .headers = {{"Location", own + "/host"}}};
			if(request.path == "/short") return {.status = 302, .headers = {{"Location", "/host"}}};
			return {.headers = {{"Content-Type", "text/plain"}}, .body = "host=" + request.header("Host")};
		});
		const std::string shown = "http://münchen.test:" + site.portText();
		for(const std::string path : {"/whole", "/short"}) {
			const programAnswer run = test.ft({"http", "--host", "münchen.test", site.url() + path});
			test.check("a redirect within a pinned host with letters outside ASCII stays pinned", run.exit == 0
				&& run.says("host=xn--mnchen-3ya.test"), run.all());
			test.check("and is shown as it was written", run.says("302 " + shown + path + " → " + shown + "/host\n"),
				run.all());
		}
	}

	void tokenLogin(testCase& test) {
		const fakeServer site = fakeServer::web([](const webRequest& request) -> webReply {
			const std::string own = "http://127.0.0.1:" + std::to_string(request.port);
			if(request.path == "/old") return {.status = 302, .headers = {{"Location", own + "/new"}}};
			std::string body = "no login";
			if(request.header("Authorization") == LOGIN) body = "login kept";
			return {.headers = {{"Content-Type", "text/plain"}}, .body = body};
		});
		test.answers("a login without a user is kept on a redirect",
			test.ft({"http", "http://:token@127.0.0.1:" + site.portText() + "/old"}), 0, "login kept");
	}

	void unreadableRedirects(testCase& test) {
		const std::string noGzip = text::repeat("moved ", 100000);
		const std::string cutGzip("\x1F\x8B\x08\0\0\0\0\0\0\x03", 10);
		const fakeServer site = fakeServer::web([&](const webRequest& request) -> webReply {
			if(request.path == "/new") return {.headers = {{"Content-Type", "text/plain"}}, .body = "arrived"};
			webReply reply = {.status = static_cast<int>(text::toInteger(request.path.substr(1))),
				.headers = {{"Location", "/new"}, {"Content-Encoding", "gzip"}}, .body = noGzip};
			if(request.query == "cut") reply.body = cutGzip;
			return reply;
		});
		for(const std::string status : {"301", "302", "303", "307", "308"}) {
			for(const std::string body : {"", "?cut"}) {
				test.answers("a " + status + " is followed though its body does not unpack",
					test.ft({"http", site.url() + "/" + status + body}), 0, "arrived");
			}
		}
		test.answers("a page whose body does not unpack is still told as broken off",
			test.ft({"http", site.url() + "/200"}), 0, "the body is not in the encoding its header names");
	}

	const testGroup GROUP("defects", {{"host names outside ASCII", foreignNames},
		{"the name that does not resolve", blamedName}, {"links to a next page", links},
		{"a pinned name outside ASCII", pinnedForeignName}, {"a login that is a token alone", tokenLogin},
		{"redirects whose body does not unpack", unreadableRedirects}});
}
