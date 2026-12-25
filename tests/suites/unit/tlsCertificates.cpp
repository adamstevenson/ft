// ft tls against local servers whose certificates are self-signed, issued by an authority the system does not know, or
// expired, and against a port that does not speak TLS; the last test needs a network.
#include "listeningPorts.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "tlsServers.h"

#include <openssl/pem.h>
#include <openssl/x509v3.h>

namespace {
	programAnswer askedAt(const testCase& test, const std::string& port, const Strings& arguments) {
		Strings command = {"tls", "--port", port};
		command.insert(command.end(), arguments.begin(), arguments.end());
		return test.ft(command);
	}

	void checkStarted(testCase& test, const std::string& kind, const fakeServer& server) {
		test.check("tls test server (" + kind + ") starts", listeningPorts::takesConnections(server.portText()),
			"port " + server.portText());
	}

	testCertificate newAuthority() {
		return testCertificate({.commonName = "ft test CA", .isAuthority = true});
	}

	testCertificate leafOf(const testCertificate& issuer) {
		testCertificate::request request = tlsServers::leafRequest();
		request.issuer = &issuer;
		return testCertificate(request);
	}

	void selfSigned(testCase& test) {
		test.write("self.pem", testCertificate(tlsServers::leafRequest()).withKey());
		const fakeServer server = tlsServers::showing("self.pem");
		checkStarted(test, "self", server);
		const std::string port = server.portText();
		const programAnswer run = askedAt(test, port, {"--servername", "ft.test", "127.0.0.1"});
		const std::string first = run.verdict();
		test.check("tls sums up the certificate in its first line: name, expiry and why it does not verify",
			run.exit == 0 && text::startsWith(first, "127.0.0.1:" + port) && regex::matches("~expires in (29|30) days~", first)
			&& text::contains(first, "does not verify: self-signed"), run.all());
		const std::string moment = R"(\d{4}-\d\d-\d\d \d\d:\d\d UTC)";
		test.check("tls shows subject, issuer and the validity dates",
			regex::matches(R"(~^subject: +CN=ft\.test$~m)", run.output)
			&& regex::matches(R"(~^issuer: +CN=ft\.test~m)", run.output)
			&& regex::matches("~^valid: +" + moment + " to " + moment + "~m", run.output), run.output);
		test.check("tls lists the names the certificate covers and says the requested one matches",
			regex::matches(R"(~^names: +ft\.test, \*\.ft\.test, 127\.0\.0\.1; ft\.test matches$~m)", run.output), run.output);
		test.check("tls names the TLS version and cipher", regex::matches(R"(~^connection: +TLSv1\.[23] \S+~m)", run.output),
			run.output);
		test.check("tls gives the chain length", regex::matches("~^chain: +1 certificate~m", run.output), run.output);

		const programAnswer recorded = test.ft({"--records", "tls", "--port", port, "--servername", "ft.test", "127.0.0.1"});
		const std::string data = recorded.json()["data"].text();
		test.check("tls --records data is field TAB raw value: ISO dates, whole days, one name per row",
			regex::matches(R"(~^not_after\t\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$~m)", data)
			&& regex::matches(R"(~^days_left\t(29|30)$~m)", data)
			&& text::contains(data, "name\tft.test\nname\t*.ft.test\n") && text::contains(data, "problem\tself-signed\n")
			&& !text::contains(data, "expires in"), recorded.output);
	}

	void hostNames(testCase& test) {
		test.write("self.pem", testCertificate(tlsServers::leafRequest()).withKey());
		const fakeServer server = tlsServers::showing("self.pem");
		const std::string port = server.portText();
		const programAnswer deep = askedAt(test, port, {"--servername", "deep.ft.test", "127.0.0.1"});
		test.check("tls matches a name through a wildcard", deep.says("deep.ft.test matches *.ft.test"), deep.all());
		const programAnswer other = askedAt(test, port, {"--servername", "other.test", "127.0.0.1"});
		test.check("tls says when the requested name is not covered",
			text::contains(other.verdict(), "hostname mismatch") && other.says("other.test does not match"), other.all());
		const programAnswer address = askedAt(test, port, {"--ip", "127.0.0.1", "ft.test"});
		test.check("tls --ip connects to that address and asks for the host name", address.exit == 0
			&& text::startsWith(address.output, "ft.test:" + port + " at 127.0.0.1") && address.says("ft.test matches"),
			address.all());
	}

	void authorities(testCase& test) {
		const testCertificate authority = newAuthority();
		test.write("authority.pem", authority.certificate());
		test.write("issued.pem", leafOf(authority).withKey(authority.certificate()));
		const fakeServer server = tlsServers::showing("issued.pem");
		checkStarted(test, "issued", server);
		const std::string port = server.portText();
		const programAnswer unknown = askedAt(test, port, {"--servername", "ft.test", "127.0.0.1"});
		test.check("tls names an issuer the system CA store does not hold",
			unknown.says("unknown issuer: ft test CA is not in the system CA store")
			&& regex::matches("~^chain: +2 certificates~m", unknown.output), unknown.all());
		const programAnswer given = askedAt(test, port,
			{"--servername", "ft.test", "--ca-file", "authority.pem", "127.0.0.1"});
		test.check("tls verifies a chain against a given CA file",
			text::contains(given.verdict(), "verifies") && !given.says("does not verify"), given.all());

		// The CA that issued the certificate is in the system's store for this call, and not in the file given.
		test.write("trusted/" + authority.subjectHash() + ".0", authority.certificate());
		test.write("other.pem", testCertificate(tlsServers::leafRequest()).certificate());
		testEnvironment::set("SSL_CERT_DIR", test.pathOf("trusted"));
		const programAnswer beside = askedAt(test, port, {"--servername", "ft.test", "--ca-file", "other.pem", "127.0.0.1"});
		test.check("tls trusts nothing beside a given CA file", beside.says("unknown issuer: ft test CA is not in"),
			beside.all());
	}

	std::string pemOf(X509* certificate) {
		BIO* memory = BIO_new(BIO_s_mem());
		PEM_write_bio_X509(memory, certificate);
		char* bytes = nullptr;
		const long size = BIO_get_mem_data(memory, &bytes);
		const std::string pem(bytes, static_cast<std::size_t>(size));
		BIO_free(memory);
		return pem;
	}

	// The certificate made one for clients alone and signed anew, as a testCertificate has no purpose of its own.
	// '' when OpenSSL cannot make it.
	std::string forClientsAlone(const testCertificate& leaf, const testCertificate& issuer) {
		const std::string pem = leaf.certificate();
		const std::string key = issuer.key();
		BIO* pemBytes = BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size()));
		BIO* keyBytes = BIO_new_mem_buf(key.data(), static_cast<int>(key.size()));
		X509* certificate = PEM_read_bio_X509(pemBytes, nullptr, nullptr, nullptr);
		EVP_PKEY* issuerKey = PEM_read_bio_PrivateKey(keyBytes, nullptr, nullptr, nullptr);
		X509_EXTENSION* purpose = X509V3_EXT_conf_nid(nullptr, nullptr, NID_ext_key_usage, "clientAuth");
		std::string changed;
		const bool isMade = certificate != nullptr && issuerKey != nullptr && purpose != nullptr;
		if(isMade && X509_add_ext(certificate, purpose, -1) == 1
			&& X509_sign(certificate, issuerKey, EVP_sha256()) > 0) {
			changed = pemOf(certificate);
		}
		X509_EXTENSION_free(purpose);
		EVP_PKEY_free(issuerKey);
		X509_free(certificate);
		BIO_free(keyBytes);
		BIO_free(pemBytes);
		return changed;
	}

	void checkChain(testCase& test, const std::string& pem, const std::string& reason) {
		test.write("faulty.pem", pem);
		const fakeServer server = tlsServers::showing("faulty.pem");
		programAnswer run;
		// One that ends now has expired a second later.
		waitFor([&]() {
			run = askedAt(test, server.portText(), {"--servername", "ft.test", "--ca-file", "authority.pem", "127.0.0.1"});
			return run.says(reason);
		}, 3);
		test.check("tls says what is wrong with a chain: " + reason,
			run.says("does not verify: " + reason) && !run.says("unknown issuer"), run.all());
	}

	// Chains to a root that is trusted, with something else wrong in each.
	void faultyChains(testCase& test) {
		const testCertificate authority = newAuthority();
		test.write("authority.pem", authority.certificate());
		const testCertificate lapsed({.commonName = "ft lapsed CA", .days = 0, .isAuthority = true, .issuer = &authority});
		checkChain(test, leafOf(lapsed).withKey(lapsed.certificate()),
			"ft lapsed CA in its chain: certificate has expired");
		testCertificate::request plainRequest = tlsServers::leafRequest();
		plainRequest.commonName = "ft plain middle";
		plainRequest.issuer = &authority;
		const testCertificate plainMiddle(plainRequest);
		checkChain(test, leafOf(plainMiddle).withKey(plainMiddle.certificate()),
			"ft plain middle in its chain: invalid CA certificate");
		const testCertificate client({.commonName = "ft.test", .names = {"DNS:ft.test"}, .issuer = &authority});
		const std::string clientOnly = forClientsAlone(client, authority);
		if(clientOnly.empty()) test.stop("OpenSSL cannot make the certificate for clients alone");
		checkChain(test, clientOnly + authority.certificate() + client.key(),
			"unsuitable certificate purpose");
	}

	void expired(testCase& test) {
		testCertificate::request request = tlsServers::leafRequest();
		request.days = 0;
		test.write("expired.pem", testCertificate(request).withKey());
		const fakeServer server = tlsServers::showing("expired.pem");
		checkStarted(test, "expired", server);
		programAnswer run;
		const bool isTold = waitFor([&]() {
			run = askedAt(test, server.portText(), {"--servername", "ft.test", "127.0.0.1"});
			return regex::matches(R"(~EXPIRED \d+s ago~)", run.verdict());
		});
		test.check("tls says how long ago a certificate expired", isTold, run.all());
	}

	void noTls(testCase& test) {
		const fakeServer plain = tlsServers::plain();
		checkStarted(test, "plain", plain);
		const programAnswer failed = askedAt(test, plain.portText(), {"127.0.0.1"});
		test.check("tls says in one sentence when the port does not speak TLS, exit 2", failed.exit == 2
			&& text::countOf(text::trim(failed.output), "\n") == 0 && failed.says("TLS handshake failed"), failed.all());
		const programAnswer closed = askedAt(test, std::to_string(loopbackSocket::unusedPort()), {"127.0.0.1"});
		test.check("tls says in one sentence when the connection is refused, exit 2",
			closed.exit == 2 && closed.says("refused"), closed.all());
	}

	// OpenSSL's settings may name providers without a cipher, as those of a machine held to FIPS do when that provider
	// is missing.
	void noCiphers(testCase& test) {
		const testCertificate certificate({.commonName = "ft.test"});
		test.write("server.pem", certificate.withKey());
		const fakeServer server = fakeServer::web([](const webRequest&) -> webReply { return {}; },
			test.pathOf("server.pem"));
		test.write("openssl.cnf",
			"openssl_conf = start\n[start]\nproviders = named\n[named]\nbase = base\n[base]\nactivate = 1\n");
		const programOptions options = {
			.environment = testEnvironment::with({{"OPENSSL_CONF", test.pathOf("openssl.cnf")}})};
		const std::string reason = "no TLS session can be made: ";
		test.answers("tls says why it cannot shake hands",
			test.ft({"tls", "127.0.0.1:" + server.portText()}, options), 2, reason);
		test.answers("and so does reach", test.ft({"reach", server.url()}, options), 2, reason);
	}

	void publicSite(testCase& test) {
		const programAnswer run = test.ft({"tls", "example.com"});
		if(run.exit == 2) return;
		test.check("tls of a public site verifies against the system CA store", text::contains(run.verdict(), "verifies"),
			run.all());
	}

	const testGroup GROUP("unit", {{"tls of a self-signed certificate", selfSigned}, {"tls host names", hostNames},
		{"tls authorities", authorities}, {"tls chains that are faulty", faultyChains},
		{"tls of an expired certificate", expired}, {"tls of a port without it", noTls},
		{"tls without a cipher", noCiphers}, {"tls of a public site", publicSite}});
}
