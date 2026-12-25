// ft tls, reach and dns: an unknown alert, a name's final dot, a CA file of no use, names of many addresses, and a DNS
// server whose own name does not resolve.
#include "fakeServers.h"
#include "process.h"
#include "testCase.h"
#include "testCertificates.h"
#include "testEnvironment.h"

namespace {
	void unknownAlert(testCase& test) {
		const fakeServer odd([](servedConnection& connection) {
			connection.read(4096);
			connection.write(std::string_view("\x15\x03\x03\x00\x02\x02\xC8", 7));
		});
		test.answers("tls names an alert that OpenSSL has no words for",
			test.ft({"tls", "--port", odd.portText(), "127.0.0.1"}), 2, "TLS alert 200");
		const loopbackSocket open;
		const programAnswer both = test.ft({"reach", open.place(), "https://127.0.0.1:" + odd.portText()});
		test.check("reach answers for the other targets too", both.says("connected to " + open.place())
			&& both.says("TLS alert 200"), both.all());
	}

	void certificateNames(testCase& test) {
		const testCertificate certificate({.commonName = "ft.test", .names = {"DNS:ft.test"}});
		test.write("server.pem", certificate.withKey());
		test.write("garbage.pem", "garbage\n");
		const fakeServer server([](servedConnection&) {}, "server.pem");
		const auto asked = [&](const std::string& name, const std::string& authorities) {
			return test.ft({"tls", "--port", server.portText(), "--servername", name, "--ca-file", authorities,
				"127.0.0.1"});
		};
		test.answers("tls takes a name with its final dot for the same name", asked("ft.test.", "server.pem"), 0,
			"verifies against");
		test.answers("tls refuses a CA file that holds no certificate", asked("ft.test", "garbage.pem"), 1,
			"cannot read certificates from");
	}

	// Lets a name have these addresses for the programs of this test.
	void setAddresses(testCase& test, const Strings& addresses) {
		std::string script = "#!/bin/sh\n";
		for(const std::string& address : addresses) script += "echo '" + address + " STREAM many.test'\n";
		test.write("bin/getent", script, 0755);
		testEnvironment::set("PATH", test.pathOf("bin") + ":" + process::environmentValue("PATH"));
	}

	void manyAddresses(testCase& test) {
		const loopbackSocket listener;
		Strings addresses;
		for(int number = 11; number <= 14; number++) addresses.push_back("127.0.0." + std::to_string(number));
		addresses.push_back("127.0.0.1");
		setAddresses(test, addresses);
		test.answers("reach goes on to the fifth address while none has answered",
			test.ft({"reach", "many.test:" + listener.portText()}), 0, "connected to");
		addresses.pop_back();
		for(int number = 15; number <= 30; number++) addresses.push_back("127.0.0." + std::to_string(number));
		setAddresses(test, addresses);
		test.answers("and says how many it did not try", test.ft({"reach", "many.test:" + listener.portText()}), 2,
			"; 4 more addresses not tried");
	}

	void unknownDnsServer(testCase& test) {
		test.answers("dns says when the name of the server does not resolve",
			test.ft({"dns", "--server", "no-such-host.invalid", "example.test"}), 2, "couldn't get address for");
	}

	const testGroup GROUP("defects", {{"an unknown TLS alert", unknownAlert},
		{"names and CA files of tls", certificateNames}, {"a name of many addresses", manyAddresses},
		{"an unknown DNS server", unknownDnsServer}});
}
