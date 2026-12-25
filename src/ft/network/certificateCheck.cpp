#include "certificateCheck.h"

#include "fail.h"
#include "files.h"
#include "networkTarget.h"
#include "opensslReason.h"
#include "shownPath.h"
#include "wallClock.h"
#include "wording.h"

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
		return {std::shared_ptr<X509_STORE>(X509_STORE_new(), releaseStore()), label};
	}

	// Adds the certificates of a file or folder. '' when that is done, else why it is not.
	std::string addTo(const trustStore& trust, const std::string& path) {
		ERR_clear_error();
		int isAdded = 0;
		if(files::isFolder(path)) {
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

	long long epochOf(const ASN1_TIME* time) {
		std::tm broken = {};
		ASN1_TIME_to_tm(time, &broken);
		return ::timegm(&broken);
	}

	// The DNS names and addresses of the subjectAltName extension.
	Strings alternativeNames(const X509* certificate) {
		Strings names;
		const std::unique_ptr<GENERAL_NAMES, releaseNames> alternatives(
			static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(certificate, NID_subject_alt_name, nullptr, nullptr)));
		const int count = sk_GENERAL_NAME_num(alternatives.get());
		for(int index = 0; index < count; index++) {
			GENERAL_NAME* alternative = sk_GENERAL_NAME_value(alternatives.get(), index);
			if(alternative->type != GEN_DNS && alternative->type != GEN_IPADD) continue;
			// "DNS:ft.test", "IP Address:127.0.0.1"
			const std::unique_ptr<BIO, releaseOutput> output(BIO_new(BIO_s_mem()));
			GENERAL_NAME_print(output.get(), alternative);
			char* bytes = nullptr;
			const long size = BIO_get_mem_data(output.get(), &bytes);
			const std::string printed(bytes, static_cast<std::size_t>(size));
			names.push_back(text::trim(printed.substr(printed.find(':') + 1)));
		}
		return names;
	}

	std::string span(long long seconds) {
		if(seconds < DAY) return duration::age(seconds);
		return quantity::of(seconds / DAY, "day", "days");
	}

	bool isSameAddress(const std::string& first, const std::string& second) {
		return networkTarget::isAddress(first)
			&& networkTarget::addressBytes(first) == networkTarget::addressBytes(second);
	}
}

trustStore trustStore::system() {
	trustStore trust = emptyStore("the system CA store");
	for(const std::string path : {X509_get_default_cert_file(), X509_get_default_cert_dir()}) {
		if(!files::exists(path)) continue;
		const std::string trouble = addTo(trust, path);
		if(!trouble.empty()) trust.label += " (which lacks " + path + ": " + trouble + ")";
	}
	return trust;
}

trustStore trustStore::file(const std::string& path) {
	if(!files::isFile(path)) fail("CA file " + path + " does not exist");
	trustStore trust = emptyStore(shownPath::of(path));
	const std::string trouble = addTo(trust, path);
	if(!trouble.empty()) fail("cannot read certificates from " + trust.label + ": " + trouble);
	return trust;
}

certificateCheck::certificateCheck(const std::vector<certificatePointer>& chain, const std::string& requestedName,
	const trustStore& trust)
	: requested(networkTarget::withoutFinalDot(text::lower(requestedName))), label(trust.label),
		verification(verify(chain, trust)), now(wallClock::now()) {
	for(const certificatePointer& certificate : chain) {
		chainSubjects.push_back(partsOf(X509_get_subject_name(certificate.get())));
		chainIssuers.push_back(partsOf(X509_get_issuer_name(certificate.get())));
	}
	const X509* own = chain[0].get();
	validFromTime = epochOf(X509_get0_notBefore(own));
	validToTime = epochOf(X509_get0_notAfter(own));
	coveredNames = alternativeNames(own);
	const std::string common = commonName(chainSubjects[0]);
	if(coveredNames.empty() && !common.empty()) coveredNames.push_back(common);
}

std::string certificateCheck::subject() const {
	return shown(chainSubjects[0]);
}

std::string certificateCheck::issuer() const {
	return shown(chainIssuers[0]);
}

std::string certificateCheck::holder() const {
	const std::string common = commonName(chainSubjects[0]);
	if(!common.empty()) return common;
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
	const std::string parent = requested.substr(std::min(requested.find('.'), requested.size() - 1) + 1);
	for(const std::string& name : coveredNames) {
		const std::string lowered = text::lower(name);
		if(lowered == requested || isSameAddress(lowered, requested)) return name;
		if(!parent.empty() && lowered == "*." + parent) return name;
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
	return problems;
}

std::pair<std::string, std::string> certificateCheck::chainProblem() const {
	const auto& [error, depth, holder] = verification;
	if(error == X509_V_OK || (depth == 0 && isDateError(error))) return {};
	if(error == X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT) return {"self-signed", "self-signed"};
	// The root the chain claims to lead to.
	if(lacksIssuer(error)) {
		return {"unknown-issuer", "unknown issuer: " + shortName(chainIssuers.back()) + " is not in " + label};
	}
	std::string words = X509_verify_cert_error_string(error);
	if(depth > 0) words = holder + " in its chain: " + words;
	return {"invalid-chain", words};
}

// The intermediates the server sent go to OpenSSL as untrusted helpers, the way a client uses them.
certificateCheck::chainVerification certificateCheck::verify(const std::vector<certificatePointer>& chain,
	const trustStore& trust) {
	const std::unique_ptr<STACK_OF(X509), releaseStack> sent(sk_X509_new_null());
	for(const certificatePointer& certificate : chain) sk_X509_push(sent.get(), certificate.get());
	const std::unique_ptr<X509_STORE_CTX, releaseStoreContext> context(X509_STORE_CTX_new());
	X509_STORE_CTX_init(context.get(), trust.certificates.get(), chain[0].get(), sent.get());
	X509_STORE_CTX_set_purpose(context.get(), X509_PURPOSE_SSL_SERVER);
	if(X509_verify_cert(context.get()) == 1) return {};
	chainVerification failed;
	failed.error = X509_STORE_CTX_get_error(context.get());
	failed.depth = X509_STORE_CTX_get_error_depth(context.get());
	if(failed.error == X509_V_OK) failed.error = X509_V_ERR_UNSPECIFIED;
	const X509* concerned = X509_STORE_CTX_get_current_cert(context.get());
	if(concerned != nullptr) failed.holder = shortName(partsOf(X509_get_subject_name(concerned)));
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
	for(const auto& [attribute, values] : name) pairs.push_back(attribute + "=" + text::join("+", values));
	return text::join(", ", pairs);
}

std::string certificateCheck::commonName(const distinguishedName& name) {
	const Strings values = name.get("CN");
	if(values.size() != 1) return "";
	return values[0];
}

std::string certificateCheck::shortName(const distinguishedName& name) {
	const std::string common = commonName(name);
	if(!common.empty()) return common;
	return shown(name);
}
