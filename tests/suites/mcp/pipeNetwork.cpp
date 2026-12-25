// The network tools as steps: dns, tls, reach and http answer in records, so a next step counts their data rows, never
// the sentence, notes or field labels around them. Everything runs on 127.0.0.1.
#include "basedCalls.h"
#include "fakeServers.h"
#include "regex.h"
#include "testCertificates.h"

namespace {
	using basedCalls::step;
	using mcpSuite::callPipe;
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	void reached(testCase& test) {
		const loopbackSocket listener;
		const reply run = callPipe(Json::list({step("reach", {{"target", listener.place()}}),
			step("tally", {{"pipe", "text"}, {"pattern", "\\t(\\w+)$"}})}));
		test.check("ft_reach feeds tally its address TAB ms TAB outcome rows, not its sentence",
			!run.isError && regex::matches("~^\\s+1  connected$~m", run.text) && run.says("1 distinct"), run.text);
	}

	void resolved(testCase& test) {
		if(!regex::matches("~^\\s*127\\.0\\.0\\.1\\s+(.*\\s)?localhost(\\s|$)~m", test.read("/etc/hosts"))) return;
		const std::string silent = "127.0.0.1:" + std::to_string(loopbackSocket::unusedPort());
		const reply run = callPipe(Json::list({step("dns", {{"name", "localhost"}, {"server", silent}}),
			step("tally", {{"pipe", "text"}, {"pattern", "\\t(\\w+)$"}})}));
		test.check("ft_dns feeds tally one value TAB type row per record, its warning kept out of the data",
			!run.isError && regex::matches("~^\\s+\\d+  hosts$~m", run.text) && run.says("1 distinct"), run.text);
	}

	void certificate(testCase& test) {
		test.write("pipe-tls.pem", testCertificate({.commonName = "pipe.test"}).withKey());
		const fakeServer server([](servedConnection&) {}, test.pathOf("pipe-tls.pem"));
		const reply run = callPipe(Json::list({step("tls", {{"host", "127.0.0.1"}, {"port", server.port()}}),
			step("stats", {{"pipe", "text"}, {"pattern", "^days_left\\t(-?\\d+)$"}, {"stats", "count,sum"}})}));
		test.check("ft_tls feeds stats its field TAB raw value rows: days_left is a plain number", !run.isError
			&& regex::matches("~^count\\s+1$~m", run.text) && regex::matches("~^sum\\s+(29|30)$~m", run.text), run.text);
	}

	webReply answerFor(const webRequest& request) {
		webReply answer = {.headers = {{"Content-Type", "text/plain"}}, .body = "one\ntwo\n"};
		if(request.target == "/accept") {
			answer.body = "accept=" + request.header("Accept") + "\n";
		} else if(const auto page = regex::first("~^/pages/([123])$~", request.target)) {
			const long long number = text::toInteger((*page)[1]);
			answer.body = "[1, 2]";
			if(number < 3) answer.headers.emplace_back("Link", "</pages/" + std::to_string(number + 1) + ">; rel=\"next\"");
		} else if(text::startsWith(request.target, "/b/")) {
			answer.body = "one\nthree\n";
		}
		return answer;
	}

	void pages(testCase& test) {
		const fakeServer server = fakeServer::web(answerFor);
		reply run = callPipe(Json::list({step("http", {{"url", server.url() + "/a/x"}}),
			step("grep", {{"pipe", "text"}, {"pattern", "two|OK"}})}));
		test.check("ft_http hands the body on as data, without its summary and headers",
			!run.isError && run.says("two") && !text::contains(mcpSuite::lastStepText(run.text), "200 OK"), run.text);
		run = callPipe(Json::list({step("http", {{"url", server.url() + "/a/x"}, {"compare", server.url() + "/b"}}),
			step("tally", {{"pipe", "text"}, {"pattern", "^([^\\t]+)\\t"}})}));
		test.check("ft_http compare hands on one row per difference, what TAB A TAB B", !run.isError
			&& regex::matches("~^\\s+1  line 2$~m", run.text) && regex::matches("~^\\s+1  size$~m", run.text)
			&& run.says("2 distinct"), run.text);
		run = callTool("ft_http", Json::object({{"url", server.url() + "/accept"},
			{"headers", Json::object({{"Accept", "application/json"}})}}));
		test.check("ft_http takes headers as an object of names and values, as well as a list of \"Name: value\"",
			!run.isError && run.says("accept=application/json"), run.text);
		run = callTool("ft_http", Json::object({{"url", server.url() + "/pages/1"}, {"paginate", true}}));
		test.check("ft_http paginate=true reads every page",
			!run.isError && run.says("3 pages, 6 items") && !run.says("note: stopped"), run.text);
	}

	const testGroup GROUP("mcp", {{"rows of ft_reach", reached}, {"rows of ft_dns", resolved},
		{"rows of ft_tls", certificate},
		{"pages of ft_http", pages}});
}
