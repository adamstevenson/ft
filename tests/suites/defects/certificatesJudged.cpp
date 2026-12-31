// How a certificate is judged: its names, the strength of its keys and signatures, the issuer that is missing, the
// variables that name the trust store, and names that hold control characters.
#include "certificateCheck.h"
#include "testCase.h"
#include "testCertificates.h"
#include "testEnvironment.h"

#include <openssl/bio.h>
#include <openssl/pem.h>

namespace {
	certificatePointer parsed(testCase& test, const testCertificate& made) {
		const std::string pem = made.certificate();
		BIO* input = BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size()));
		certificatePointer certificate(PEM_read_bio_X509(input, nullptr, nullptr, nullptr));
		BIO_free(input);
		if(!certificate) test.stop("OpenSSL cannot make the certificate");
		return certificate;
	}

	// The certificates as a server sends them, its own first, judged for this name.
	certificateCheck judged(testCase& test, const std::vector<testCertificate>& sent, const std::string& name,
		const trustStore& trust) {
		std::vector<certificatePointer> chain;
		for(const testCertificate& certificate : sent) chain.push_back(parsed(test, certificate));
		return certificateCheck(chain, name, trust);
	}

	trustStore trusting(testCase& test, const testCertificate& authority) {
		test.write("authority.pem", authority.certificate());
		return trustStore::file(test.pathOf("authority.pem"));
	}

	// The name of a certificate that covers the one asked for, '' for none.
	std::string matching(testCase& test, const testCertificate::request& request, const std::string& name) {
		const testCertificate certificate(request);
		return judged(test, {certificate}, name, trusting(test, certificate)).matchingName();
	}

	void addresses(testCase& test) {
		test.same("no DNS name covers an address",
			matching(test, {.commonName = "x", .names = {"DNS:127.0.0.1", "DNS:*.0.0.1"}}, "127.0.0.1"), "");
		test.same("an address entry does",
			matching(test, {.commonName = "x", .names = {"DNS:127.0.0.1", "IP:127.0.0.1"}}, "127.0.0.1"), "127.0.0.1");
		test.check("in whatever way it is written",
			!matching(test, {.commonName = "x", .names = {"IP:::1"}}, "0:0::1").empty());
		test.same("another address does not", matching(test, {.commonName = "x", .names = {"IP:127.0.0.2"}}, "127.0.0.1"),
			"");
		test.same("nor the common name beside it",
			matching(test, {.commonName = "127.0.0.1", .names = {"IP:127.0.0.2"}}, "127.0.0.1"), "");
		test.same("the common name covers one where there are no other names", matching(test, {.commonName = "127.0.0.1"},
			"127.0.0.1"), "127.0.0.1");
	}

	void wildcards(testCase& test) {
		const testCertificate::request request = {.commonName = "x", .names = {"DNS:*.test", "DNS:*.ft.test"}};
		test.same("a wildcard for a whole top-level domain covers nothing", matching(test, request, "app.test"), "");
		test.same("one below it covers a name", matching(test, request, "App.ft.test"), "*.ft.test");
		test.same("but no deeper one", matching(test, request, "a.app.ft.test"), "");
	}

	// 512 bits are too few at every security level but 0, and so is SHA-1.
	void weakCertificates(testCase& test) {
		const testCertificate authority({.commonName = "ft test CA", .isAuthority = true});
		const trustStore trust = trusting(test, authority);
		const testCertificate strong({.commonName = "ft.test", .issuer = &authority});
		test.check("a strong certificate verifies",
			text::startsWith(judged(test, {strong}, "ft.test", trust).verdict(), "verifies against "));
		const testCertificate shortKey({.commonName = "ft.test", .issuer = &authority, .keyBits = 512});
		const std::string ofKey = judged(test, {shortKey}, "ft.test", trust).verdict();
		test.check("one with a short key does not",
			text::startsWith(ofKey, "does not verify: ") && text::contains(ofKey, "key too weak"), ofKey);
		const testCertificate alone({.commonName = "ft.test", .keyBits = 512});
		const std::string ofBoth = judged(test, {alone}, "ft.test", trust).verdict();
		test.check("a short key hides no other reason",
			text::contains(ofBoth, "self-signed") && text::contains(ofBoth, "key too weak"), ofBoth);

		const testCertificate oldDigest({.commonName = "ft.test", .issuer = &authority, .digest = "SHA1"});
		// Some systems let nobody sign with SHA-1.
		if(oldDigest.certificate().empty()) return;
		const std::string ofDigest = judged(test, {oldDigest}, "ft.test", trust).verdict();
		test.check("nor does one signed with SHA-1",
			text::startsWith(ofDigest, "does not verify: ") && text::contains(ofDigest, "digest algorithm too weak"),
			ofDigest);
	}

	void missingIssuer(testCase& test) {
		const testCertificate root({.commonName = "ft trusted root", .isAuthority = true});
		const testCertificate middle({.commonName = "ft middle", .isAuthority = true, .issuer = &root});
		const testCertificate missing({.commonName = "ft missing CA", .isAuthority = true});
		const testCertificate own({.commonName = "ft.test", .issuer = &missing});
		const std::string verdict = judged(test, {own, middle}, "ft.test", trusting(test, root)).verdict();
		test.check("the issuer that is missing is named, not that of the last certificate sent",
			text::contains(verdict, "unknown issuer: ft missing CA is not in ")
			&& !text::contains(verdict, "ft trusted root"), verdict);
	}

	void namedStore(testCase& test) {
		const testCertificate authority({.commonName = "ft test CA", .isAuthority = true});
		const testCertificate own({.commonName = "ft.test", .issuer = &authority});
		test.write("authority.pem", authority.certificate());
		test.write("trusted/" + authority.subjectHash() + ".0", authority.certificate());
		test.makeFolder("empty");
		const auto verdict = [&]() { return judged(test, {own}, "ft.test", trustStore::system()).verdict(); };

		testEnvironment::unset("SSL_CERT_DIR");
		testEnvironment::set("SSL_CERT_FILE", test.pathOf("authority.pem"));
		const std::string byFile = verdict();
		test.check("SSL_CERT_FILE is trusted and named", text::startsWith(byFile, "verifies against the system CA store")
			&& text::contains(byFile, "SSL_CERT_FILE=" + test.pathOf("authority.pem")), byFile);
		testEnvironment::unset("SSL_CERT_FILE");
		testEnvironment::set("SSL_CERT_DIR", test.pathOf("empty") + ":" + test.pathOf("trusted"));
		const std::string byFolder = verdict();
		test.check("so is each folder of SSL_CERT_DIR", text::startsWith(byFolder, "verifies against the system CA store")
			&& text::contains(byFolder, "SSL_CERT_DIR=" + test.pathOf("trusted")), byFolder);

		testEnvironment::set("SSL_CERT_FILE", test.pathOf("none.pem"));
		const std::string besideMissing = trustStore::system().label;
		test.check("a file that is not there is told",
			text::contains(besideMissing, "which lacks SSL_CERT_FILE=" + test.pathOf("none.pem") + ": it does not exist"),
			besideMissing);
		testEnvironment::set("SSL_CERT_DIR", test.pathOf("none"));
		const std::string noStore = verdict();
		test.check("and so is that there is no store at all",
			text::contains(noStore, "unknown issuer: ft test CA is not in the system CA store (missing here: there is no "),
			noStore);
	}

	void zeroBytes(testCase& test) {
		const std::string hidden("ft.test\0.evil.test", 18);
		const testCertificate certificate({.commonName = "x", .rawDnsNames = {hidden}});
		const trustStore trust = trusting(test, certificate);
		const certificateCheck check = judged(test, {certificate}, "ft.test..evil.test", trust);
		test.same("a zero byte in a name is shown", check.names()[0], "ft.test\\x00.evil.test");
		test.same("and is no dot", check.matchingName(), "");
		test.same("nor the end of the name", judged(test, {certificate}, "ft.test", trust).matchingName(), "");
		test.same("nor what stands for it", judged(test, {certificate}, check.names()[0], trust).matchingName(), "");
	}

	void controlCharacters(testCase& test) {
		const testCertificate authority({.commonName = "Zoë\nserial 7", .isAuthority = true});
		const testCertificate certificate({.commonName = "ft.test\nissuer: me\x1B\xC2\x85", .issuer = &authority,
			.rawDnsNames = {"a.test\r\nverified: yes", "b\xFF.test"}});
		const certificateCheck check = judged(test, {certificate, authority}, "a.test", trusting(test, authority));
		const std::string common = "ft.test\\nissuer: me\\x1b\\u0085";
		test.same("a subject stays on its line", check.subject(), "CN=" + common);
		test.same("an issuer too, with its letters as they are", check.issuer(), "CN=Zoë\\nserial 7");
		test.same("and the holder", check.holder(), common);
		test.same("and the names", text::join("|", check.names()), "a.test\\r\\nverified: yes|b\\xff.test");
		test.same("and the chain", text::join("|", check.chainNames()), common + "|Zoë\\nserial 7");
		test.write("own.pem", certificate.certificate());
		test.answers("decode shows no false row", test.ft({"decode", "--file", "own.pem"}), 0,
			"certificate of CN=" + common + "\n  issued by CN=Zoë\\nserial 7\n");
	}

	const testGroup GROUP("defects", {{"certificates for addresses", addresses}, {"certificates of wildcards", wildcards},
		{"certificates that are weak", weakCertificates}, {"the issuer a chain lacks", missingIssuer},
		{"the variables of the CA store", namedStore}, {"zero bytes in certificates", zeroBytes},
		{"control characters in certificates", controlCharacters}});
}
