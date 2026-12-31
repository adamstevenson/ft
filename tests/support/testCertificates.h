#pragma once
#include "text.h"

#include <memory>
#include <string>

struct x509_st;
struct evp_pkey_st;

// A certificate made for a test, with its key.
class testCertificate {
public:
	struct request {
		std::string commonName;
		// It covers these beside its common name: "DNS:ft.test", "IP:127.0.0.1".
		Strings names = {};
		// The days from now to its end; 0 or less for one that has expired.
		int days = 30;
		// It may sign others.
		bool isAuthority = false;
		// The one that signs it; without one it signs itself.
		const testCertificate* issuer = nullptr;
		int keyBits = 2048;
		// What its signature is made with, by OpenSSL's name.
		std::string digest = "SHA256";
		// DNS names byte for byte, in place of names, whose text cannot hold a zero byte or a line break.
		Strings rawDnsNames = {};
	};

	explicit testCertificate(const request& request);

	// In PEM.
	std::string certificate() const;
	std::string key() const;
	// The certificate, then the key, as a server reads them; a chain goes between.
	std::string withKey(const std::string& chain = "") const;
	// The name a folder of trusted certificates has it under, less the ".0".
	std::string subjectHash() const;

private:
	std::shared_ptr<x509_st> own;
	std::shared_ptr<evp_pkey_st> ownKey;
};
