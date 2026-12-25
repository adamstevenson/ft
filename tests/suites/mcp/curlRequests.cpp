// The curl of ft_exec only reads: it sends no content of a file, and speaks no protocol in which a URL holds what is
// sent.
#include "basedCalls.h"
#include "fakeServers.h"

namespace {
	using basedCalls::callInBase;
	using reply = mcpClient::reply;

	reply curl(Strings options, const std::string& url) {
		options.push_back(url);
		return callInBase("ft_exec", {{"command", "curl"}, {"args", options}});
	}

	webReply echoed(const webRequest& request) {
		return {.body = "x=" + request.header("X-Asked") + " cookie=" + request.header("Cookie") + "\n"};
	}

	void valuesOfFiles(testCase& test) {
		test.write("held.txt", "X-Asked: secret\nSet-Cookie: api_key=secret\n");
		test.write("s", "Set-Cookie: api_key=secret\n");
		const fakeServer server = fakeServer::web(echoed);
		const std::vector<Strings> readingFiles = {{"-H", "@held.txt"}, {"-sH", "@held.txt"}, {"--header", "@held.txt"},
			{"--header=@held.txt"}, {"-b", "held.txt"}, {"-sb", "@held.txt"}, {"--cookie", "held.txt"}, {"-bs"},
			{"--url", "@held.txt"}};
		for(const Strings& options : readingFiles) {
			const reply run = curl(options, server.url());
			test.check("ft_exec refuses curl " + text::join(" ", options) + ", whose value is in a file",
				run.isError && run.says("is refused") && run.says("a file"), run.text);
		}
	}

	void valuesInTheCall(testCase& test) {
		const fakeServer server = fakeServer::web(echoed);
		const reply run = curl({"-s", "-H", "X-Asked: me@home", "-b", "a=1"}, server.url());
		test.check("a header and a cookie given in the call are sent", run.says("x=me@home cookie=a=1"), run.text);
		const reply empty = curl({"-s", "-b", "", "--url"}, server.url());
		test.check("an empty cookie, which only turns cookies on, is taken", empty.says("x= cookie="), empty.text);
	}

	void otherProtocols(testCase& test) {
		test.write("seen.txt", "");
		const std::string seen = test.pathOf("seen.txt");
		const fakeServer server([&](servedConnection& connection) {
			files::append(seen, connection.read(100));
		});
		for(const std::string scheme : {"gopher", "dict", "telnet"}) {
			const reply run = curl({"-m", "2"}, scheme + "://127.0.0.1:" + server.portText() + "/_flush_all");
			test.check("ft_exec's curl speaks no " + scheme, run.says("exit 1,") || run.says("exit 1 "), run.text);
			test.check("and says so", run.says("\"" + scheme + "\"") && test.read("seen.txt").empty(), run.text);
		}
		const reply job = callInBase("ft_job", {{"action", "start"}, {"command", "curl"},
			{"args", Strings{"-m", "2", "gopher://127.0.0.1:" + server.portText() + "/_flush_all"}}});
		test.check("nor does that of ft_job", job.says("\"gopher\"") && test.read("seen.txt").empty(), job.text);
		test.write("page.txt", "a page\n");
		const reply run = curl({"-s"}, "file://" + test.pathOf("page.txt"));
		test.check("it still reads a file:// URL", run.says("a page"), run.text);
	}

	const testGroup GROUP("mcp", {{"curl values read from files", valuesOfFiles},
		{"curl values given in the call", valuesInTheCall}, {"protocols of curl", otherProtocols}});
}
