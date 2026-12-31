#pragma once
#include <memory>
#include <openssl/x509.h>
#include <string>
#include <vector>

struct releaseCertificate {
	void operator()(X509* certificate) const { X509_free(certificate); }
};

using certificatePointer = std::unique_ptr<X509, releaseCertificate>;

// A TLS handshake on a connected socket that keeps the certificate whatever it is: verification is off for the
// handshake, so a self-signed or expired certificate can still be read, and certificateCheck judges it
// afterwards.
struct tlsHandshake {
	bool completed = false;
	// Why it did not complete.
	std::string failure;
	long long milliseconds = 0;
	std::string protocol;
	std::string cipher;
	int bits = 0;
	// The server's own first, then the ones it sent with it. Never empty once completed.
	std::vector<certificatePointer> chain;

	// The name is sent without the final dot of its absolute form, which RFC 6066 keeps out of a handshake.
	static tlsHandshake on(int socket, const std::string& serverName, int timeoutSeconds);
	// How strong a client here wants keys and signatures to be, as OpenSSL and its settings have it; 0, for any, when
	// OpenSSL can make no client.
	static int securityLevel();
};
