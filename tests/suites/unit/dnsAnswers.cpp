// ft dns: records, aliases and names that are not there, asked of a server of the test's own; the last test needs a
// network.
#include "fakeServers.h"
#include "regex.h"
#include "testCase.h"

namespace {
	programAnswer asked(const testCase& test, const fakeDnsServer& server, const Strings& arguments) {
		Strings command = {"dns", "--server", server.place()};
		command.insert(command.end(), arguments.begin(), arguments.end());
		return test.ft(command);
	}

	bool isOneSentence(const programAnswer& answer) {
		return text::countOf(text::trim(answer.output), "\n") == 0;
	}

	void records(testCase& test) {
		const fakeDnsServer server;
		const programAnswer all = asked(test, server, {"ft.test"});
		test.check("dns counts the records and names the server that answered in its first line", all.exit == 0
			&& regex::matches(R"(~^ft\.test: 1 A, 1 AAAA, 1 MX, 1 TXT, 1 NS; answered by 127\.0\.0\.1#)"
				+ std::to_string(server.port()) + R"( in \d+ ms\n~)", all.output), all.all());
		test.check("dns lists every record type with its value",
			regex::matches(R"(~^A +127\.0\.0\.7 +ttl 300$~m)", all.output)
			&& regex::matches("~^AAAA +::7 ~m", all.output) && regex::matches(R"(~^MX +10 mail\.ft\.test ~m)", all.output)
			&& regex::matches("~^TXT +\"v=spf1 -all\" ~m", all.output)
			&& regex::matches(R"(~^NS +ns1\.ft\.test ~m)", all.output), all.output);
		const programAnswer recorded = test.ft({"--records", "dns", "--server", server.place(), "www.ft.test"});
		test.same("dns --records data is one record value per line, TAB its type, with no labels", recorded.json()["data"],
			"ft.test\tCNAME\n127.0.0.7\tA\n::7\tAAAA\n10 mail.ft.test\tMX\nv=spf1 -all\tTXT\nns1.ft.test\tNS\n");
		const programAnswer alias = asked(test, server, {"www.ft.test"});
		test.check("dns follows a CNAME chain and says the name is an alias",
			alias.exit == 0 && text::contains(alias.verdict(), "an alias of ft.test")
			&& regex::matches(R"(~^CNAME +www\.ft\.test → ft\.test ~m)", alias.output)
			&& regex::matches(R"(~^A +127\.0\.0\.7 ~m)", alias.output), alias.all());
		const programAnswer mail = asked(test, server, {"--type", "mx", "ft.test"});
		test.check("dns --type asks for one type alone",
			mail.exit == 0 && text::startsWith(mail.output, "ft.test: 1 MX;") && !mail.says("127.0.0.7"), mail.all());
		const programAnswer reverse = asked(test, server, {"127.0.0.7"});
		test.check("dns of an address is a reverse lookup",
			reverse.exit == 0 && regex::matches(R"(~^PTR +ft\.test ~m)", reverse.output), reverse.all());
	}

	void namesNotThere(testCase& test) {
		const fakeDnsServer server;
		const programAnswer nothing = asked(test, server, {"nothing.ft.test"});
		test.check("dns answers a name that does not exist with one sentence that rules out /etc/hosts, exit 2",
			nothing.exit == 2 && isOneSentence(nothing) && nothing.says("NXDOMAIN") && nothing.says("/etc/hosts")
			&& nothing.says("Host header"), nothing.all());
		const programAnswer empty = asked(test, server, {"empty.ft.test"});
		test.check("dns says when a name exists but has none of the records asked for, exit 2",
			empty.exit == 2 && empty.says("exists but has no A, AAAA, MX, TXT or NS records"), empty.all());
		const programAnswer unaddressed = asked(test, server, {"noaddress.ft.test"});
		test.check("dns points out a name DNS knows but gives no address, the way a dev domain often is",
			unaddressed.exit == 0 && unaddressed.says("note: noaddress.ft.test has no address in DNS")
			&& unaddressed.says("Host header"), unaddressed.all());
	}

	void hostsFile(testCase& test) {
		if(!regex::matches(R"(~^\s*127\.0\.0\.1\s+(.*\s)?localhost(\s|$)~m)", test.read("/etc/hosts"))) return;
		const fakeDnsServer server;
		const programAnswer mapped = asked(test, server, {"localhost"});
		test.check("dns warns when /etc/hosts maps a name DNS does not know, naming what this machine and DNS each return",
			mapped.exit == 0
			&& regex::matches(R"(~^note: WARNING: /etc/hosts maps localhost to [^\n]*127\.0\.0\.1~m)", mapped.output)
			&& mapped.says("getent") && mapped.says("DNS has no address"), mapped.all());
	}

	void refusals(testCase& test) {
		const std::string closed = "127.0.0.1:" + std::to_string(loopbackSocket::unusedPort());
		const programAnswer silent = test.ft({"dns", "--server", closed, "ft.test"});
		test.check("dns says in one sentence when no DNS server answered, exit 2",
			silent.exit == 2 && isOneSentence(silent) && silent.says("no DNS server answered"), silent.all());
		const programAnswer bogus = test.ft({"dns", "--type", "BOGUS", "ft.test"});
		test.check("dns refuses a record type it does not know", bogus.exit == 1 && bogus.complains("BOGUS"), bogus.errors);
	}

	void publicName(testCase& test) {
		const programAnswer run = test.ft({"dns", "example.com"});
		if(run.says("no DNS server answered")) return;
		test.check("dns of a public name names the resolver from /etc/resolv.conf",
			run.exit == 0 && text::contains(run.verdict(), "the nameserver in /etc/resolv.conf")
			&& regex::matches(R"(~^A +\d~m)", run.output), run.all());
	}

	const testGroup GROUP("unit", {{"dns records", records}, {"dns names that are not there", namesNotThere},
		{"dns beside /etc/hosts", hostsFile}, {"dns refusals", refusals}, {"dns of a public name", publicName}});
}
