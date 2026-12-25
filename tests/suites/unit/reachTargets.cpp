// ft reach: whether a port takes a connection, how fast, and why not. A listening socket the test holds is reachable
// without an accept().
#include "fakeServers.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"
#include "tlsServers.h"

#include <unistd.h>

namespace {
	std::string closedPort() {
		return std::to_string(loopbackSocket::unusedPort());
	}

	void openPort(testCase& test) {
		const loopbackSocket listener;
		const std::string port = listener.portText();
		const programAnswer address = test.ft({"reach", listener.place()});
		test.check("reach says it connected, to which address and how fast", address.exit == 0
			&& regex::matches(R"(~^connected to 127\.0\.0\.1:)" + port + R"( in \d+ ms~)", address.output), address.all());
		test.check("reach of a port of this machine names the process listening on it",
			regex::matches(R"(~ ms; listening on 127\.0\.0\.1 \(tcp\), pid )" + std::to_string(::getpid()) + R"( \S~)",
				address.output), address.output);
		const programAnswer recorded = test.ft({"--records", "reach", "localhost:" + port});
		const std::string data = recorded.json()["data"].text();
		test.check("reach --records data is address TAB connect ms TAB outcome, one row per address",
			regex::matches(R"(~^127\.0\.0\.1\t\d+\tconnected$~m)", data) && !text::contains(data, "resolved"), recorded.output);
		const programAnswer name = test.ft({"reach", "localhost:" + port});
		test.check("reach resolves a name, times it and tries every address",
			name.exit == 0 && regex::matches(R"(~^resolved localhost in \d+ ms: ~m)", name.output)
			&& regex::matches(R"(~^  127\.0\.0\.1 +connected in \d+ ms$~m)", name.output), name.all());
		const programAnswer apart = test.ft({"reach", "--port", port, "localhost"});
		test.check("reach takes the port as port", apart.exit == 0 && apart.says("connected to 127.0.0.1:" + port),
			apart.all());
		const programAnswer url = test.ft({"reach", "http://127.0.0.1:" + port + "/"});
		test.check("reach of an http url makes no TLS handshake", url.exit == 0 && !url.says("TLS"), url.all());
	}

	void severalTargets(testCase& test) {
		const loopbackSocket listener;
		const std::string open = listener.place();
		const std::string port = closedPort();
		const std::string closed = "127.0.0.1:" + port;
		const std::string refusal = "cannot reach " + closed + ": 127.0.0.1 refused the connection";
		const programAnswer alone = test.ft({"reach", closed});
		test.check("reach answers a refused connection in one sentence, exit 2",
			alone.exit == 2 && text::trim(alone.output) == refusal, alone.all());
		const programAnswer two = test.ft({"reach", open, closed});
		test.check("reach tries several targets in one call: a verdict over them, then a sentence each", two.exit == 0
			&& text::startsWith(two.output, "1 of 2 reached: " + open + "; refused (1): " + closed + "\n")
			&& regex::matches(R"(~^connected to 127\.0\.0\.1:)" + listener.portText() + R"( in \d+ ms; listening on ~m)",
				two.output) && two.says("\n" + refusal), two.all());
		const programAnswer four = test.ft({"reach", closed, open, "no-such-host.invalid:80", "localhost:" + port});
		test.check("reach groups the unreached targets by outcome on its one verdict line", four.exit == 0
			&& four.verdict() == "1 of 4 reached: " + open + "; refused (2): " + closed + ", localhost:" + port
				+ "; unresolved (1): no-such-host.invalid:80"
			&& four.says("\n" + refusal), four.all());
		const programAnswer none = test.ft({"reach", closed, "no-such-host.invalid:80"});
		test.check("reach of several targets none of which answers is one sentence, exit 2", none.exit == 2
			&& text::countOf(text::trim(none.output), "\n") == 0 && text::startsWith(none.output, "reached none of 2"),
			none.all());
	}

	// A queue of one connection that is full drops the next SYN, so a connect to it hangs, for two minutes by itself.
	void fullQueue(testCase& test) {
		const loopbackSocket full({.backlog = 0});
		startedProgram queued({"bash", "-c", "exec 3<>/dev/tcp/127.0.0.1/" + full.portText() + "; echo ready; read"},
			{.isSpokenTo = true});
		if(queued.line() != "ready") test.stop("no connection to queue");
		const programAnswer run = test.ft({"reach", "--timeout", "1", full.place()});
		test.check("reach answers a connection that hangs with the timeout, exit 2",
			run.exit == 2 && run.says("timed out after 1s") && run.seconds < 20, run.all());
	}

	void secureUrls(testCase& test) {
		test.write("self.pem", testCertificate(tlsServers::leafRequest()).withKey());
		const fakeServer secure = tlsServers::showing("self.pem");
		const programAnswer completed = test.ft({"reach", secure.url() + "/x"});
		test.check("reach of an https url also says whether the TLS handshake completes and the certificate verifies",
			completed.exit == 0 && regex::matches(R"(~^TLS handshake completed in \d+ ms: TLSv1\.[23]~m)", completed.output)
			&& completed.says("does not verify: self-signed"), completed.all());
		const fakeServer plain = tlsServers::plain();
		const programAnswer failed = test.ft({"reach", "https://127.0.0.1:" + plain.portText() + "/"});
		test.check("reach says when TCP connects but the TLS handshake fails, exit 2",
			failed.exit == 2 && failed.says("TLS handshake failed") && failed.says("connected"), failed.all());
	}

	void unusable(testCase& test) {
		const programAnswer unresolved = test.ft({"reach", "no-such-host.invalid:80"});
		test.check("reach says when the name does not resolve on this machine, exit 2",
			unresolved.exit == 2 && unresolved.says("no-such-host.invalid does not resolve"), unresolved.all());
		const programAnswer portless = test.ft({"reach", "example.test"});
		test.check("reach without a port says how to give one", portless.exit == 1 && portless.complains("port"),
			portless.errors);
	}

	const testGroup GROUP("unit", {{"reach of an open port", openPort}, {"reach of several targets", severalTargets},
		{"reach of a full queue", fullQueue}, {"reach of https urls", secureUrls},
		{"reach of an unusable target", unusable}});
}
