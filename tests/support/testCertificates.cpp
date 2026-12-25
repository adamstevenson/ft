#include "testCertificates.h"

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

namespace {
	constexpr int KEY_BITS = 2048;
	constexpr long SECONDS_PER_DAY = 86400;
	constexpr long VERSION_3 = 2;

	void addExtension(X509* certificate, X509* issuer, int kind, const std::string& value) {
		X509V3_CTX context;
		X509V3_set_ctx(&context, issuer, certificate, nullptr, nullptr, 0);
		X509_EXTENSION* extension = X509V3_EXT_conf_nid(nullptr, &context, kind, value.c_str());
		if(extension == nullptr) return;
		X509_add_ext(certificate, extension, -1);
		X509_EXTENSION_free(extension);
	}

	void giveSerial(X509* certificate) {
		std::uint32_t serial = 0;
		RAND_bytes(reinterpret_cast<unsigned char*>(&serial), sizeof(serial));
		ASN1_INTEGER_set(X509_get_serialNumber(certificate), static_cast<long>(serial >> 1));
	}

	std::string textOf(BIO* memory) {
		char* bytes = nullptr;
		const long size = BIO_get_mem_data(memory, &bytes);
		std::string text(bytes, static_cast<std::size_t>(size));
		BIO_free(memory);
		return text;
	}
}

testCertificate::testCertificate(const request& request)
	: own(X509_new(), X509_free), ownKey(EVP_RSA_gen(KEY_BITS), EVP_PKEY_free) {
	X509* certificate = own.get();
	X509_set_version(certificate, VERSION_3);
	giveSerial(certificate);
	// One that has expired began before it ended.
	long begins = 0;
	if(request.days <= 0) begins = (request.days - 1) * SECONDS_PER_DAY;
	X509_gmtime_adj(X509_getm_notBefore(certificate), begins);
	X509_gmtime_adj(X509_getm_notAfter(certificate), request.days * SECONDS_PER_DAY);
	X509_set_pubkey(certificate, ownKey.get());
	X509_NAME* name = X509_get_subject_name(certificate);
	X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_UTF8,
		reinterpret_cast<const unsigned char*>(request.commonName.c_str()), -1, -1, 0);
	const testCertificate* signer = request.issuer;
	if(signer == nullptr) signer = this;
	X509_set_issuer_name(certificate, X509_get_subject_name(signer->own.get()));
	if(request.isAuthority) {
		addExtension(certificate, signer->own.get(), NID_basic_constraints, "critical,CA:TRUE");
		addExtension(certificate, signer->own.get(), NID_key_usage, "keyCertSign,cRLSign");
	}
	if(!request.names.empty()) {
		addExtension(certificate, signer->own.get(), NID_subject_alt_name, text::join(",", request.names));
	}
	X509_sign(certificate, signer->ownKey.get(), EVP_sha256());
}

std::string testCertificate::certificate() const {
	BIO* memory = BIO_new(BIO_s_mem());
	PEM_write_bio_X509(memory, own.get());
	return textOf(memory);
}

std::string testCertificate::key() const {
	BIO* memory = BIO_new(BIO_s_mem());
	PEM_write_bio_PrivateKey(memory, ownKey.get(), nullptr, nullptr, 0, nullptr, nullptr);
	return textOf(memory);
}

std::string testCertificate::withKey(const std::string& chain) const {
	return certificate() + chain + key();
}

std::string testCertificate::subjectHash() const {
	return text::format("%08lx", X509_subject_name_hash(own.get()));
}
