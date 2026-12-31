#include "certificateCheck.h"

#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "networkTarget.h"
#include "opensslReason.h"
#include "process.h"
#include "shownPath.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <ctime>
#include <openssl/err.h>
#include <openssl/x509v3.h>
#include <openssl/x509_vfy.h>

namespace {
	constexpr long long DAY = 86400;

	struct releaseStore {
		void operator()(X509_STORE* store) const { X509_STORE_free(store); }
	};

	struct releaseStoreContext {
		void operator()(X509_STORE_CTX* context) const { X509_STORE_CTX_free(context); }
	};

	struct releaseStack {
		void operator()(STACK_OF(X509)* certificates) const { sk_X509_free(certificates); }
	};

	struct releaseNames {
		void operator()(GENERAL_NAMES* names) const { GENERAL_NAMES_free(names); }
	};

	struct releaseOutput {
		void operator()(BIO* output) const { BIO_free(output); }
	};

	trustStore emptyStore(const std::string& label) {
		const std::shared_ptr<X509_STORE> certificates(X509_STORE_new(), releaseStore());
		if(!certificates) fail("OpenSSL cannot make a store for certificates");
		return {certificates, label, tlsHandshake::securityLevel()};
	}

	// A file or folder that the system store is read from.
	struct storePlace {
		std::string path;
		// What the label calls it: its path, or "SSL_CERT_FILE=/etc/own.pem".
		std::string name;
		bool isFolder;
		// By a variable, in place of the path OpenSSL was built with.
		bool isChosen;
	};

	// An empty variable counts as none. That of the folder may name several.
	std::vector<storePlace> placesFrom(const std::string& variable, const std::string& builtIn, bool isFolder) {
		const std::string value = process::environmentValue(variable);
		if(value.empty()) return {{builtIn, builtIn, isFolder, false}};
		Strings paths = {value};
		if(isFolder) paths = text::split(":", value);
		std::vector<storePlace> places;
		for(const std::string& path : paths) {
			if(!path.empty()) places.push_back({path, variable + "=" + shownPath::onOneLine(path), isFolder, true});
		}
		return places;
	}

	// Adds the certificates of a file or folder. '' when that is done, else why it is not.
	std::string addTo(const trustStore& trust, const std::string& path, bool isFolder) {
		ERR_clear_error();
		int isAdded = 0;
		if(isFolder) {
			isAdded = X509_STORE_load_path(trust.certificates.get(), path.c_str());
		} else {
			isAdded = X509_STORE_load_file(trust.certificates.get(), path.c_str());
		}
		if(isAdded == 1) return "";
		// The first error is the cause, and OpenSSL's own come after it.
		const unsigned long problem = ERR_peek_error();
		if(problem == 0) return "it holds none";
		return opensslReason::of(problem);
	}

	// Whether the chain leads to no certificate of the trust store.
	bool lacksIssuer(int error) {
		return error == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT || error == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY
			|| error == X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN || error == X509_V_ERR_UNABLE_TO_VERIFY_LEAF_SIGNATURE;
	}

	bool isDateError(int error) {
		return error == X509_V_ERR_CERT_HAS_EXPIRED || error == X509_V_ERR_CERT_NOT_YET_VALID;
	}

	// A key or a signature below the security level.
	bool isWeakness(int error) {
		return error == X509_V_ERR_EE_KEY_TOO_SMALL || error == X509_V_ERR_CA_KEY_TOO_SMALL
			|| error == X509_V_ERR_CA_MD_TOO_WEAK;
	}

	long long epochOf(const ASN1_TIME* time) {
		std::tm broken = {};
		ASN1_TIME_to_tm(time, &broken);
		return ::timegm(&broken);
	}

	std::string bytesOf(const ASN1_STRING* string) {
		const auto size = static_cast<std::size_t>(ASN1_STRING_length(string));
		return {reinterpret_cast<const char*>(ASN1_STRING_get0_data(string)), size};
	}

	// "127.0.0.1", of what OpenSSL prints as "IP Address:127.0.0.1".
	std::string shownAddress(GENERAL_NAME* address) {
		const std::unique_ptr<BIO, releaseOutput> output(BIO_new(BIO_s_mem()));
		if(!output || GENERAL_NAME_print(output.get(), address) != 1) return "(an address that cannot be shown)";
		char* bytes = nullptr;
		const long size = BIO_get_mem_data(output.get(), &bytes);
		const std::string printed(bytes, static_cast<std::size_t>(size));
		return text::trim(printed.substr(printed.find(':') + 1));
	}

	// A byte that is a character by itself, or no part of any.
	std::string escapedByte(char byte) {
		if(byte == '\n') return "\\n";
		if(byte == '\t') return "\\t";
		if(byte == '\r') return "\\r";
		if(byte >= ' ' && byte <= '~') return std::string(1, byte);
		return text::format("\\x%02x", static_cast<unsigned>(static_cast<unsigned char>(byte)));
	}

	// The text with an escape for each control character, line separator and byte outside UTF-8.
	std::string escaped(const std::string& bytes) {
		std::string written;
		std::size_t at = 0;
		while(at < bytes.size()) {
			const std::size_t length = encoding::characterLength(bytes, at);
			if(length < 2) {
				written += escapedByte(bytes[at]);
				at++;
				continue;
			}
			const char32_t code = encoding::codePointAt(bytes, at);
			if(code < 0xA0 || code == 0x2028 || code == 0x2029) {
				written += text::format("\\u%04x", static_cast<unsigned>(code));
			} else {
				written += bytes.substr(at, length);
			}
			at += length;
		}
		return written;
	}

	std::string span(long long seconds) {
		if(seconds < DAY) return duration::age(seconds);
		return quantity::of(seconds / DAY, "day", "days");
	}

	// A wildcard with one label after it, *.com, covers nothing, as OpenSSL has it.
	bool coversHost(const std::string& name, const std::string& host) {
		const std::string lowered = text::lower(name);
		if(lowered == host) return true;
		const std::size_t dot = host.find('.');
		if(dot == text::npos) return false;
		const std::string parent = host.substr(dot + 1);
		return text::contains(parent, ".") && lowered == "*." + parent;
	}
}

trustStore trustStore::system() {
	trustStore trust = emptyStore("the system CA store");
	std::vector<storePlace> places = placesFrom(X509_get_default_cert_file_env(), X509_get_default_cert_file(), false);
	for(const storePlace& folder : placesFrom(X509_get_default_cert_dir_env(), X509_get_default_cert_dir(), true)) {
		places.push_back(folder);
	}
	Strings missing;
	Strings notes;
	for(const storePlace& place : places) {
		if(!files::exists(place.path)) {
			missing.push_back("no " + place.name);
			if(place.isChosen) notes.push_back("which lacks " + place.name + ": it does not exist");
			continue;
		}
		const std::string trouble = addTo(trust, place.path, place.isFolder);
		if(!trouble.empty()) {
			notes.push_back("which lacks " + place.name + ": " + trouble);
		} else if(place.isChosen) {
			notes.push_back(place.name);
		}
	}
	if(missing.size() == places.size()) notes = {"missing here: there is " + text::join(" and ", missing)};
	if(!notes.empty()) trust.label += " (" + text::join("; ", notes) + ")";
	return trust;
}

trustStore trustStore::file(const std::string& path) {
	if(!files::isFile(path)) fail("CA file " + path + " does not exist");
	trustStore trust = emptyStore(shownPath::of(path));
	const std::string trouble = addTo(trust, path, false);
	if(!trouble.empty()) fail("cannot read certificates from " + trust.label + ": " + trouble);
	return trust;
}

certificateCheck::certificateCheck(const std::vector<certificatePointer>& chain, const std::string& requestedName,
	const trustStore& trust)
	: requested(networkTarget::withoutFinalDot(text::lower(requestedName))), label(trust.label),
		verification(verify(chain, trust, 0)), now(wallClock::now()) {
	// OpenSSL tells the first error alone, and a short key would hide who issued the certificate.
	if(trust.securityLevel > 0) strength = verify(chain, trust, trust.securityLevel);
	for(const certificatePointer& certificate : chain) {
		chainSubjects.push_back(partsOf(X509_get_subject_name(certificate.get())));
	}
	const X509* own = chain[0].get();
	ownIssuer = partsOf(X509_get_issuer_name(own));
	validFromTime = epochOf(X509_get0_notBefore(own));
	validToTime = epochOf(X509_get0_notAfter(own));
	addAlternativeNames(own);
	const std::string common = commonName(chainSubjects[0]);
	if(!covered.empty() || common.empty()) return;
	coveredNames.push_back(escaped(common));
	const std::string address = networkTarget::addressBytes(common);
	if(address.empty()) {
		covered.push_back({common, false});
	} else {
		covered.push_back({address, true});
	}
}

// The DNS names and addresses of the subjectAltName extension.
void certificateCheck::addAlternativeNames(const X509* certificate) {
	const std::unique_ptr<GENERAL_NAMES, releaseNames> alternatives(
		static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(certificate, NID_subject_alt_name, nullptr, nullptr)));
	const int count = sk_GENERAL_NAME_num(alternatives.get());
	for(int index = 0; index < count; index++) {
		GENERAL_NAME* alternative = sk_GENERAL_NAME_value(alternatives.get(), index);
		if(alternative->type == GEN_DNS) {
			covered.push_back({bytesOf(alternative->d.dNSName), false});
			coveredNames.push_back(escaped(covered.back().bytes));
		} else if(alternative->type == GEN_IPADD) {
			covered.push_back({bytesOf(alternative->d.iPAddress), true});
			coveredNames.push_back(shownAddress(alternative));
		}
	}
}

std::string certificateCheck::subject() const {
	return shown(chainSubjects[0]);
}

std::string certificateCheck::issuer() const {
	return shown(ownIssuer);
}

std::string certificateCheck::holder() const {
	const std::string common = commonName(chainSubjects[0]);
	if(!common.empty()) return escaped(common);
	if(coveredNames.empty()) return "(no name)";
	return coveredNames[0];
}

long long certificateCheck::daysLeft() const {
	const long long left = validToTime - now;
	long long days = left / DAY;
	if(left % DAY < 0) days--;
	return days;
}

std::string certificateCheck::expiryText() const {
	if(now < validFromTime) return "not valid until " + date(validFromTime);
	return untilExpiry(validToTime, now);
}

std::string certificateCheck::untilExpiry(long long validTo, long long now) {
	if(validTo < now) return "EXPIRED " + span(now - validTo) + " ago";
	return "expires in " + span(validTo - now);
}

std::string certificateCheck::date(long long time) {
	return wallClock::format("Y-m-d H:i", time, "UTC") + " UTC";
}

std::string certificateCheck::matchingName() const {
	const std::string address = networkTarget::addressBytes(requested);
	for(std::size_t index = 0; index < covered.size(); index++) {
		const auto& [bytes, isAddress] = covered[index];
		if(isAddress == address.empty()) continue;
		if(isAddress && bytes == address) return coveredNames[index];
		if(!isAddress && coversHost(bytes, requested)) return coveredNames[index];
	}
	return "";
}

orderedMap<std::string, std::string> certificateCheck::problems() const {
	orderedMap<std::string, std::string> problems;
	if(now < validFromTime) problems["not-yet-valid"] = "not valid until " + date(validFromTime);
	if(validToTime < now) problems["expired"] = "expired";
	if(matchingName().empty()) {
		problems["hostname-mismatch"] = "hostname mismatch: " + requested + " is not among its names";
	}
	const auto [kind, words] = chainProblem();
	if(!kind.empty()) problems[kind] = words;
	if(isWeakness(strength.error)) problems["weak-certificate"] = wordsFor(strength);
	return problems;
}

std::pair<std::string, std::string> certificateCheck::chainProblem() const {
	const int error = verification.error;
	if(error == X509_V_OK || (verification.depth == 0 && isDateError(error))) return {};
	if(error == X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT) return {"self-signed", "self-signed"};
	if(lacksIssuer(error)) {
		return {"unknown-issuer", "unknown issuer: " + verification.issuer + " is not in " + label};
	}
	return {"invalid-chain", wordsFor(verification)};
}

std::string certificateCheck::wordsFor(const chainVerification& failed) {
	const std::string words = X509_verify_cert_error_string(failed.error);
	if(failed.depth == 0) return words;
	return failed.holder + " in its chain: " + words;
}

// The intermediates the server sent go to OpenSSL as untrusted helpers, the way a client uses them.
certificateCheck::chainVerification certificateCheck::verify(const std::vector<certificatePointer>& chain,
	const trustStore& trust, int securityLevel) {
	chainVerification failed;
	failed.error = X509_V_ERR_OUT_OF_MEM;
	const std::unique_ptr<STACK_OF(X509), releaseStack> sent(sk_X509_new_null());
	if(!sent) return failed;
	for(const certificatePointer& certificate : chain) {
		if(sk_X509_push(sent.get(), certificate.get()) == 0) return failed;
	}
	const std::unique_ptr<X509_STORE_CTX, releaseStoreContext> context(X509_STORE_CTX_new());
	if(!context) return failed;
	if(X509_STORE_CTX_init(context.get(), trust.certificates.get(), chain[0].get(), sent.get()) != 1) return failed;
	if(X509_STORE_CTX_set_purpose(context.get(), X509_PURPOSE_SSL_SERVER) != 1) return failed;
	X509_VERIFY_PARAM_set_auth_level(X509_STORE_CTX_get0_param(context.get()), securityLevel);
	if(X509_verify_cert(context.get()) == 1) return {};
	failed.error = X509_STORE_CTX_get_error(context.get());
	failed.depth = X509_STORE_CTX_get_error_depth(context.get());
	if(failed.error == X509_V_OK) failed.error = X509_V_ERR_UNSPECIFIED;
	const X509* concerned = X509_STORE_CTX_get_current_cert(context.get());
	if(concerned == nullptr) return failed;
	failed.holder = shortName(partsOf(X509_get_subject_name(concerned)));
	failed.issuer = shortName(partsOf(X509_get_issuer_name(concerned)));
	return failed;
}

Strings certificateCheck::chainNames() const {
	Strings names;
	for(const distinguishedName& subject : chainSubjects) names.push_back(shortName(subject));
	return names;
}

std::string certificateCheck::verdict() const {
	const orderedMap<std::string, std::string> found = problems();
	if(found.empty()) return "verifies against " + label;
	return "does not verify: " + text::join(", ", found.values());
}

certificateCheck::distinguishedName certificateCheck::partsOf(const X509_NAME* name) {
	distinguishedName parts;
	const int count = X509_NAME_entry_count(name);
	for(int index = 0; index < count; index++) {
		const X509_NAME_ENTRY* entry = X509_NAME_get_entry(name, index);
		unsigned char* value = nullptr;
		const int size = ASN1_STRING_to_UTF8(&value, X509_NAME_ENTRY_get_data(entry));
		if(size < 0) continue;
		const std::string attribute = OBJ_nid2sn(OBJ_obj2nid(X509_NAME_ENTRY_get_object(entry)));
		parts[attribute].emplace_back(reinterpret_cast<const char*>(value), static_cast<std::size_t>(size));
		OPENSSL_free(value);
	}
	return parts;
}

std::string certificateCheck::shown(const distinguishedName& name) {
	Strings pairs;
	for(const auto& [attribute, values] : name) pairs.push_back(attribute + "=" + escaped(text::join("+", values)));
	return text::join(", ", pairs);
}

std::string certificateCheck::commonName(const distinguishedName& name) {
	const Strings values = name.get("CN");
	if(values.size() != 1) return "";
	return values[0];
}

std::string certificateCheck::shortName(const distinguishedName& name) {
	const std::string common = commonName(name);
	if(!common.empty()) return escaped(common);
	return shown(name);
}
