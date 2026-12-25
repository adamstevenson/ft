// A block of PGP looks like PEM and is another format, which is no damage.
#include "testCase.h"
#include "testCertificates.h"

namespace {
	std::string block(const std::string& label) {
		return "-----BEGIN PGP " + label + "-----\nVersion: 1\n\nhQEMA5qYk1gXrW8AAQf/\n=abcd\n-----END PGP " + label
			+ "-----\n";
	}

	void namedAsPgp(testCase& test) {
		const programAnswer message = test.ft({"decode", block("MESSAGE")});
		test.answers("a message is named", message, 0, "\npgp message, which ft does not read");
		test.check("and not called damaged", !message.says("damaged"), message.all());
		test.answers("a key is named", test.ft({"decode", block("PUBLIC KEY BLOCK")}), 0,
			"\npgp public key block, which");
	}

	void amongCertificates(testCase& test) {
		test.write("mixed.pem", testCertificate({.commonName = "a.test"}).certificate() + block("SIGNATURE"));
		const programAnswer mixed = test.ft({"decode", "--file", "mixed.pem"});
		test.answers("one beside a certificate is counted as a block", mixed, 0,
			"decoded pem (auto-detected): 2 blocks\n");
		test.answers("and hides it not", mixed, 0, "certificate of CN=a.test");
	}

	void withoutItsEnd(testCase& test) {
		test.answers("one that is cut is damaged", test.ft({"decode", text::part(block("MESSAGE"), 0, 60)}), 1,
			"its END line is missing");
	}

	const testGroup GROUP("decode", {{"PGP is named", namedAsPgp}, {"PGP among certificates", amongCertificates},
		{"PGP without its end", withoutItsEnd}});
}
