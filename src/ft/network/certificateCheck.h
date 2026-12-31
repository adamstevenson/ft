#pragma once
#include "orderedMap.h"
#include "text.h"
#include "tlsHandshake.h"

#include <memory>
#include <openssl/x509_vfy.h>
#include <string>
#include <utility>
#include <vector>

// The certificates a chain must lead to: the system store, or one CA file given in its place.
struct trustStore {
	std::shared_ptr<X509_STORE> certificates;
	// With what the environment names in place of the system's files, and what is missing or could not be read.
	std::string label;
	// The one of OpenSSL that keys and signatures have to reach; 0 for any.
	int securityLevel = 0;

	// SSL_CERT_FILE and SSL_CERT_DIR count, as they do for any client that uses OpenSSL.
	static trustStore system();
	// Refuses a file that holds no certificate, as every server's would then be blamed for it.
	static trustStore file(const std::string& path);
};

// One server certificate judged the way a client judges it: its dates against the clock, its names against the
// name asked for, and its chain against a trust store. Control characters and bytes that are no text are escaped in every
// name it returns, so that none looks like a row of its own.
class certificateCheck {
public:
	certificateCheck(const std::vector<certificatePointer>& chain, const std::string& requestedName,
		const trustStore& trust);

	// "CN=ft.test, O=Example"
	std::string subject() const;
	std::string issuer() const;
	// What the certificate is for: its common name, else its first name.
	std::string holder() const;
	long long validFrom() const { return validFromTime; }
	long long validTo() const { return validToTime; }
	// Whole days, negative once expired.
	long long daysLeft() const;
	std::string expiryText() const;
	// "expires in 23 days" or "EXPIRED 4 days ago".
	static std::string untilExpiry(long long validTo, long long now);
	static std::string date(long long time);

	// The subjectAltName entries, DNS names and addresses; the common name when there are none.
	const Strings& names() const { return coveredNames; }
	const std::string& requestedName() const { return requested; }
	// The name that covers the requested one ('' for none): the same name, the same address, or a wildcard
	// standing for exactly its first label, with two more after it. A DNS name covers no address.
	std::string matchingName() const;
	// Each reason a client would refuse the certificate, by a short kind for data.
	orderedMap<std::string, std::string> problems() const;
	const std::string& trustLabel() const { return label; }
	Strings chainNames() const;
	// "verifies against the system CA store", or each reason it does not.
	std::string verdict() const;

private:
	// The values of each attribute by its short name: CN, O, C.
	using distinguishedName = orderedMap<std::string, Strings>;

	// What OpenSSL says of the chain: X509_V_OK, or the first error, how far above the server's own certificate the one
	// it concerns stands, whose that is and who issued it.
	struct chainVerification {
		int error = 0;
		int depth = 0;
		std::string holder;
		std::string issuer;
	};

	struct coveredName {
		// As the certificate has it: the text of a DNS name, the 4 or 16 bytes of an address.
		std::string bytes;
		bool isAddress = false;
	};

	std::vector<distinguishedName> chainSubjects;
	distinguishedName ownIssuer;
	std::vector<coveredName> covered;
	// The same as they are shown, each at the same place.
	Strings coveredNames;
	long long validFromTime = 0;
	long long validToTime = 0;
	std::string requested;
	std::string label;
	// Whatever the strength of its keys and signatures.
	chainVerification verification;
	// At the security level of the trust store.
	chainVerification strength;
	long long now;

	void addAlternativeNames(const X509* certificate);
	static distinguishedName partsOf(const X509_NAME* name);
	static std::string shown(const distinguishedName& name);
	// As the certificate has it; '' for a name without one, or with several.
	static std::string commonName(const distinguishedName& name);
	// The common name, the part of a name a reader looks for; the whole name without one.
	static std::string shortName(const distinguishedName& name);
	static chainVerification verify(const std::vector<certificatePointer>& chain, const trustStore& trust,
		int securityLevel);
	// The error, after the certificate of the chain that it concerns when that is not the server's own.
	static std::string wordsFor(const chainVerification& failed);
	// The kind and the words of what is wrong with the chain; '' twice for a sound one, and for what problems() says
	// of the certificate's own dates.
	std::pair<std::string, std::string> chainProblem() const;
};
