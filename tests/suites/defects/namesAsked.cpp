// ft dns: what it asks dig and what it takes the answers for. The dig here is a script that prints recorded answers and
// writes down its arguments, so no test needs a DNS server.
#include "hostNames.h"
#include "process.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	// For the answers of a script: $type is the type asked for, and reply prints what dig does of an answer, given its
	// status and then each record.
	const std::string REPLY = R"(printf '%s\n' "$*" >> "$asked"
for type; do :; done
reply() {
	printf ';; ->>HEADER<<- opcode: QUERY, status: %s, id: 1\n' "$1"
	shift
	for record; do printf '%s\n' "$record"; done
	printf ';; Query time: 1 msec\n;; SERVER: 10.0.0.2#53(10.0.0.2) (UDP)\n'
}
)";
	const std::string ADDRESS = "reply NOERROR 'a.test. 300 IN A 10.0.0.1'\n";

	// Makes this shell text the dig of this test, with nothing asked of it yet.
	void setDig(testCase& test, const std::string& answers) {
		test.write("asked.txt", "");
		test.write("bin/dig", "#!/bin/sh\nasked='" + test.pathOf("asked.txt") + "'\n" + REPLY + answers, 0755);
		testEnvironment::set("PATH", test.pathOf("bin") + ":" + process::environmentValue("PATH"));
	}

	Strings questions(const testCase& test) {
		return text::split("\n", text::trim(test.read("asked.txt")));
	}

	void oneFamily(testCase& test) {
		setDig(test, "alias='www.test. 300 IN CNAME a.test.'\n"
			"case $type in A) reply NOERROR \"$alias\" 'a.test. 300 IN A 10.0.0.1';; *) reply NOERROR \"$alias\";; esac\n");
		const programAnswer longer = test.ft({"dns", "--type", "AAAA", "www.test"});
		test.check("an alias with no AAAA record is not said to have no address", longer.exit == 0
			&& longer.says("www.test: an alias of a.test; no AAAA;") && !longer.says("no address"), longer.all());
		setDig(test, "reply NOERROR 'www.test. 300 IN CNAME a.test.'\n");
		test.answers("one with neither A nor AAAA is", test.ft({"dns", "www.test"}), 0,
			"note: www.test has no address in DNS");
	}

	void hostsOfOneFamily(testCase& test) {
		if(hostsFile::addresses("localhost") != Strings{"127.0.0.1", "::1"}) return;
		setDig(test, "case $type in A) reply NOERROR 'localhost. 300 IN A 127.0.0.1';;"
			" AAAA) reply NOERROR 'localhost. 300 IN AAAA 0:0:0:0:0:0:0:1';; *) reply NOERROR;; esac\n");
		for(const std::string& type : Strings{"A", "AAAA"}) {
			test.answers("the hosts file agrees with DNS on " + type, test.ft({"dns", "--type", type, "localhost"}), 0,
				"note: /etc/hosts maps localhost to 127.0.0.1, ::1, with the same " + type + " addresses DNS gives");
		}
		test.answers("an address is the same however it is written", test.ft({"dns", "localhost"}), 0,
			"note: /etc/hosts maps localhost to 127.0.0.1, ::1, the same addresses DNS gives");
		setDig(test, "reply NOERROR 'localhost. 300 IN AAAA ::7'\n");
		const programAnswer other = test.ft({"dns", "--type", "AAAA", "localhost"});
		test.check("another address of the type asked for is a warning that names the type",
			other.says("note: WARNING: ") && other.says("while DNS gives AAAA ::7;"), other.all());
		setDig(test, "reply NOERROR\n");
		test.answers("so is none", test.ft({"dns", "--type", "A", "localhost"}), 0, "while DNS has no A address for it;");
	}

	void hostsOfTheOtherFamily(testCase& test) {
		if(hostsFile::addresses("ip6-localhost") != Strings{"::1"}) return;
		setDig(test, "reply NOERROR\n");
		const programAnswer neither = test.ft({"dns", "--type", "A", "ip6-localhost"});
		test.check("a hosts file with an address of the other family alone is no warning", neither.exit == 0
			&& neither.says("note: /etc/hosts maps ip6-localhost to ::1; neither it nor DNS has an A address for the name")
			&& !neither.says("WARNING"), neither.all());
		setDig(test, "reply NXDOMAIN\n");
		test.answers("but for a name that DNS does not know", test.ft({"dns", "--type", "A", "ip6-localhost"}), 0,
			"while DNS has no address for it;");
	}

	void namesOutsideAscii(testCase& test) {
		setDig(test, "reply NOERROR 'xn--mnchen-3ya.de. 300 IN CNAME b.test.' 'b.test. 300 IN A 10.0.0.1'\n");
		for(const std::string& name : Strings{"m\u00fcnchen.de", "m\u00fcnchen.de.", "m\u00fcnchen\u3002de\u3002"}) {
			const programAnswer answer = test.ft({"dns", "--type", "A", name});
			test.check("a name outside ASCII is asked in its xn-- form: " + name, answer.exit == 0
				&& answer.says(" (xn--mnchen-3ya.de): an alias of b.test; 1 A;")
				&& text::startsWith(answer.output, "m\u00fcnchen")
				&& text::endsWith(questions(test).back(), "-q xn--mnchen-3ya.de -t A"),
				answer.all() + test.read("asked.txt"));
		}
		setDig(test, ADDRESS);
		for(const std::string& name : Strings{"M\u00dcNCHEN.de", "m\xFCnchen.de", "m\u00fcnchen.de/\u00fc"}) {
			test.answers("one that has no such form is refused", test.ft({"dns", name}), 1, "has no form that DNS takes");
		}
		test.same("before dig is asked", test.read("asked.txt"), "");
	}

	void settingsOfDig(testCase& test) {
		setDig(test, "if [ \"$1\" != -r ]; then echo 10.0.0.1; exit; fi\n" + ADDRESS);
		test.answers("the user's .digrc is not read", test.ft({"dns", "--type", "A", "a.test"}), 0, "a.test: 1 A;");
		setDig(test, "if [ \"$1\" = -r ]; then echo 'Invalid option: -r' >&2; exit 1; fi\n"
			"case \"$*\" in *'+noshort +ttlid +class +nottlunits +nomultiline'*) ;; *) echo 10.0.0.1; exit;; esac\n" + ADDRESS);
		test.answers("a dig without -r is told what its .digrc may have changed", test.ft({"dns", "a.test"}), 0,
			"a.test: 1 A,");
		test.same("and is given -r once", static_cast<long long>(questions(test).size()), 6);
	}

	void lostDatagrams(testCase& test) {
		const std::string silence = "echo ';; communications error to 10.0.0.2#53: timed out'\n"
			"echo ';; no servers could be reached'\nexit 9\n";
		setDig(test, "if [ $(wc -l < \"$asked\") -gt 1 ]; then " + ADDRESS + "exit; fi\n" + silence);
		test.answers("a first question that timed out is asked again", test.ft({"dns", "a.test"}), 0, "a.test: 1 A,");
		const Strings asked = questions(test);
		test.check("with a longer wait, and the others with a retry", asked.size() == 6
			&& text::contains(asked[0], "+time=2 +tries=1") && text::contains(asked[1], "+time=4 +tries=1")
			&& text::contains(asked[2], "+time=2 +tries=2"), test.read("asked.txt"));
		setDig(test, silence);
		test.answers("a server that stays silent is said to be", test.ft({"dns", "a.test"}), 2,
			"a.test: no DNS server answered (communications error to 10.0.0.2#53: timed out)");
		test.same("after two questions", static_cast<long long>(questions(test).size()), 2);
		setDig(test, "echo ';; communications error to 10.0.0.2#53: connection refused'\nexit 9\n");
		test.answers("a refused one too", test.ft({"dns", "a.test"}), 2, "connection refused");
		test.same("after one", static_cast<long long>(questions(test).size()), 1);
	}

	void placesOfServers(testCase& test) {
		setDig(test, ADDRESS);
		const std::vector<std::pair<std::string, std::string>> places = {{"10.0.0.2#53", "@10.0.0.2 -p 53 "},
			{"10.0.0.2#5353", "@10.0.0.2 -p 5353 "}, {"::1#5353", "@::1 -p 5353 "}, {"[::1]#5353", "@::1 -p 5353 "},
			{"[::1]:5353", "@::1 -p 5353 "}, {"fe80::1%eth0#53", "@fe80::1%eth0 -p 53 "}, {"ns.test", "@ns.test -p 53 "}};
		for(const auto& [place, expected] : places) {
			const programAnswer answer = test.ft({"dns", "--type", "A", "--server", place, "a.test"});
			test.check("server " + place, answer.exit == 0 && text::contains(questions(test).back(), expected),
				answer.all() + questions(test).back());
		}
		test.answers("a port that is none is refused", test.ft({"dns", "--server", "10.0.0.2#dns", "a.test"}), 1, "port");
	}

	void longValues(testCase& test) {
		const std::string value = "\"" + std::string(300, 'k') + "\"";
		setDig(test, "case $type in TXT) reply NOERROR 'a.test. 300 IN TXT " + value + "';; *) reply NOERROR;; esac\n");
		const programAnswer survey = test.ft({"dns", "a.test"});
		test.check("a value that is cut says how it is shown whole", survey.exit == 0 && !survey.says(value)
			&& survey.says("note: 1 TXT value cut; type=TXT shows it whole"), survey.all());
		const programAnswer alone = test.ft({"dns", "--type", "TXT", "a.test"});
		test.check("one type alone has its values whole", alone.exit == 0 && alone.says(value) && !alone.says("note: "),
			alone.all());
	}

	void manyValues(testCase& test) {
		std::string records;
		for(int number = 1; number <= 25; number++) records += " 'a.test. 300 IN A 10.0.0." + std::to_string(number) + "'";
		setDig(test, "reply NOERROR" + records + "\n");
		const programAnswer shown = test.ft({"dns", "--type", "A", "a.test"});
		test.check("only the shown records are capped", shown.says("10.0.0.20 ") && !shown.says("10.0.0.21")
			&& shown.says("note: 5 more A records not shown"), shown.all());
		const std::string data = test.ft({"--records", "dns", "--type", "A", "a.test"}).json()["data"].text();
		test.check("the data has them all", text::countOf(data, "\n") == 25 && text::endsWith(data, "10.0.0.25\tA\n"), data);
	}

	const testGroup GROUP("defects", {{"dns with one address family asked", oneFamily},
		{"dns beside hosts of one family", hostsOfOneFamily}, {"dns beside hosts of the other", hostsOfTheOtherFamily},
		{"dns names outside ASCII", namesOutsideAscii}, {"dns and the settings of dig", settingsOfDig},
		{"dns datagrams that are lost", lostDatagrams}, {"dns servers with their ports", placesOfServers},
		{"dns values that are long", longValues}, {"dns values that are many", manyValues}});
}
