// ft http --compare: one path asked of two servers that answer apart, B being the production site and A the dev one.
#include "fakeServers.h"
#include "listeningPorts.h"
#include "regex.h"
#include "testCase.h"

namespace {
	const std::string DEV = "dev";
	const std::string PRODUCTION = "production";

	webReply pageOf(const std::string& site, const webRequest& request) {
		const std::string plain = "text/plain;charset=UTF-8";
		if(request.path == "/same") return {.headers = {{"Content-Type", plain}}, .body = "one\ntwo\n"};
		if(request.path == "/json") {
			std::string body = R"({"name":"ft","version":1,"features":[],"legacy":"yes"})";
			if(site == DEV) body = R"({"name":"ft","version":2,"features":{"beta":true}})";
			return {.headers = {{"Content-Type", "application/json"}}, .body = body};
		}
		if(request.path == "/page") {
			return {.body = "<html><head><title>Site</title></head><body><h1>Site</h1><p>Hello from " + site
				+ "</p><p>Same footer</p></body></html>"};
		}
		if(request.path == "/status") {
			int status = 200;
			if(site == PRODUCTION) status = 404;
			return {.status = status, .headers = {{"Content-Type", plain}}, .body = "status"};
		}
		return {.headers = {{"Content-Type", plain}}, .body = "host=" + request.header("Host")};
	}

	fakeServer started(const std::string& site) {
		return fakeServer::web([site](const webRequest& request) { return pageOf(site, request); });
	}

	void checkStarted(testCase& test, const fakeServer& server) {
		test.check("http compare test server starts", listeningPorts::takesConnections(server.portText()),
			"port " + server.portText());
	}

	void differences(testCase& test) {
		const fakeServer devSite = started(DEV);
		const fakeServer liveSite = started(PRODUCTION);
		checkStarted(test, devSite);
		checkStarted(test, liveSite);
		const std::string dev = devSite.url();
		const std::string live = liveSite.url();
		const programAnswer same = test.ft({"http", "--compare", live, dev + "/same"});
		test.check("http compare says when both answers match", same.exit == 0
			&& text::startsWith(same.output, "GET /same: A and B match: 200, text/plain, the same body (8B)"), same.all());
		test.check("http compare names A and B", same.says("A = " + dev + "/same\nB = " + live + "/same\n"), same.output);
		const programAnswer json = test.ft({"http", "--compare", live, dev + "/json"});
		test.check("http compare of JSON names the changed, added and removed keys",
			json.exit == 0 && text::startsWith(json.output, "GET /json: A and B differ in body")
			&& json.says("changed  version: A 2, B 1") && json.says("only in A  features.beta: true")
			&& json.says("only in B  legacy: \"yes\""), json.all());
		const programAnswer page = test.ft({"http", "--compare", live, dev + "/page"});
		test.check("http compare of HTML shows the first differing lines of the page text",
			page.says("A and B differ in body") && regex::matches("~^  A 3: Hello from dev$~m", page.output)
			&& regex::matches("~^  B 3: Hello from production$~m", page.output) && !page.says("Same footer"), page.all());
		const programAnswer status = test.ft({"http", "--compare", live, dev + "/status"});
		test.check("http compare puts a status difference first",
			text::contains(status.verdict(), "A and B differ in status, and the bodies match")
			&& regex::matches("~^status: +A 200 OK, B 404 Not Found$~m", status.output), status.all());
		const programAnswer recorded = test.ft({"--records", "http", "--compare", live, dev + "/status"});
		const std::string data = recorded.json()["data"].text();
		test.check("http compare --records data is one difference per row: what TAB A TAB B",
			text::startsWith(data, "status\t200\t404\n") && !text::contains(data, "differ"), recorded.output);
		const programAnswer host = test.ft({"http", "--compare", live, "--host", "example.test", dev + "/host"});
		test.check("http compare sends host to A only", host.says("A = " + dev + "/host (Host: example.test)")
			&& regex::matches(R"(~^  A 1: host=example\.test$~m)", host.output)
			&& regex::matches(R"(~^  B 1: host=127\.0\.0\.1:)" + liveSite.portText() + "$~m", host.output), host.all());
	}

	void refusals(testCase& test) {
		const fakeServer devSite = started(DEV);
		const std::string page = devSite.url() + "/same";
		const programAnswer written = test.ft({"http", "--compare", devSite.url(), "--method", "POST", page});
		test.check("http compare refuses a write method, which it would send twice",
			written.exit == 1 && written.complains("twice"), written.errors);
		const programAnswer elsewhere = test.ft({"http", "--compare", "ftp://elsewhere", page});
		test.check("http compare refuses a base that is not http",
			elsewhere.exit == 1 && elsewhere.complains("ftp://elsewhere"), elsewhere.errors);
		const std::string closed = "http://127.0.0.1:" + std::to_string(loopbackSocket::unusedPort());
		const programAnswer silent = test.ft({"http", "--compare", closed, page});
		test.check("http compare says in one sentence when one side gives no response, exit 2",
			silent.exit == 2 && silent.says("B: GET " + closed + "/same → no response"), silent.all());
	}

	void oneSide(testCase& test) {
		const fakeServer devSite = started(DEV);
		const std::string page = devSite.url() + "/same";
		const programAnswer recorded = test.ft({"--records", "http", page});
		const Json record = recorded.json();
		test.check("http --records data is the body as shown, without the summary and headers",
			record["data"].text() == "one\ntwo\n" && text::contains(record["output"].text(), "200 OK"), recorded.output);
		const programAnswer named = test.ft({"http", "http://localhost:" + devSite.portText() + "/same"});
		test.check("http names the address a host name resolved to", named.exit == 0
			&& regex::matches(R"(~^address (127\.0\.0\.1|::1) port )" + devSite.portText() + "$~m", named.output), named.all());
		const programAnswer numbered = test.ft({"http", page});
		test.check("http adds no address line when the url already gives one",
			numbered.exit == 0 && !numbered.says("address "), numbered.output);
	}

	const testGroup GROUP("unit", {{"http compare of two sites", differences}, {"http compare refused", refusals},
		{"http of one side of a comparison", oneSide}});
}
