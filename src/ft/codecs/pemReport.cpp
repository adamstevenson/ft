#include "pemReport.h"

#include "certificateCheck.h"
#include "fail.h"
#include "ftReport.h"
#include "hash.h"
#include "regex.h"
#include "text.h"
#include "wording.h"

#include <algorithm>
#include <memory>
#include <openssl/bn.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <ranges>

namespace {
	const std::string OPENING = "~^-----BEGIN [A-Z0-9 ]+-----\\s*$~m";
	// What OpenSSL takes for the first line of a block, its label the group.
	const std::string BLOCK_START = "~^-----BEGIN (.*)-----\\s*$~m";
	const std::string DAMAGE = "its base64 is damaged or its END line is missing";

	template<auto release>
	struct releasedBy {
		template<typename Held>
		void operator()(Held* held) const { release(held); }
	};
	using outputPointer = std::unique_ptr<BIO, releasedBy<BIO_free>>;
	using keyPointer = std::unique_ptr<EVP_PKEY, releasedBy<EVP_PKEY_free>>;
	using requestPointer = std::unique_ptr<X509_REQ, releasedBy<X509_REQ_free>>;
	using numberPointer = std::unique_ptr<BIGNUM, releasedBy<BN_free>>;

	struct releaseText {
		void operator()(char* text) const { OPENSSL_free(text); }
	};
	using textPointer = std::unique_ptr<char, releaseText>;

	struct pemBlock {
		std::string label;
		bool isEncrypted = false;
		std::string bytes = "";
		bool isDamaged = false;
		bool isPgp = false;
	};

	// The block that a part of the text begins with, whose first line has this label.
	pemBlock blockIn(std::string_view part, const std::string& label) {
		// The checksum line of PGP is damage to OpenSSL.
		if(text::startsWith(label, "PGP ") && text::contains(part, "\n-----END " + label + "-----")) {
			return {.label = label, .isPgp = true};
		}
		const outputPointer input(BIO_new_mem_buf(part.data(), static_cast<int>(part.size())));
		char* name = nullptr;
		char* header = nullptr;
		unsigned char* content = nullptr;
		long size = 0;
		if(PEM_read_bio(input.get(), &name, &header, &content, &size) != 1) {
			ERR_clear_error();
			return {.label = label, .isDamaged = true};
		}
		const bool isEncrypted = label == PEM_STRING_PKCS8 || text::contains(header, "ENCRYPTED");
		const std::string bytes(reinterpret_cast<char*>(content), static_cast<std::size_t>(size));
		OPENSSL_free(name);
		OPENSSL_free(header);
		OPENSSL_free(content);
		return {.label = label, .isEncrypted = isEncrypted, .bytes = bytes};
	}

	// Each is read by itself, so that a damaged one hides none of those after it.
	std::vector<pemBlock> blocksOf(const std::string& text) {
		std::vector<pemBlock> blocks;
		std::string_view rest = text;
		const std::vector<regex::match> starts = regex::all(BLOCK_START, text);
		for(const regex::match& start : starts | std::views::reverse) {
			const auto offset = static_cast<std::size_t>(start.offset());
			blocks.push_back(blockIn(rest.substr(offset), start[1]));
			rest = rest.substr(0, offset);
		}
		std::ranges::reverse(blocks);
		return blocks;
	}

	const unsigned char* startOf(const std::string& bytes) {
		return reinterpret_cast<const unsigned char*>(bytes.data());
	}

	std::string serialOf(const X509* certificate) {
		const numberPointer number(ASN1_INTEGER_to_BN(X509_get0_serialNumber(certificate), nullptr));
		const textPointer digits(BN_bn2hex(number.get()));
		return text::lower(digits.get());
	}

	// "RSA, 2048 bits". There is no key where OpenSSL cannot load it, as one on a curve it does not know.
	std::string keyKind(const EVP_PKEY* key) {
		if(key == nullptr) return "of an unknown kind";
		const char* name = EVP_PKEY_get0_type_name(key);
		if(name == nullptr) return "of an unknown kind";
		return std::string(name) + ", " + std::to_string(EVP_PKEY_get_bits(key)) + " bits";
	}

	std::string certificateLines(const std::string& bytes) {
		const unsigned char* at = startOf(bytes);
		std::vector<certificatePointer> chain;
		chain.emplace_back(d2i_X509(nullptr, &at, static_cast<long>(bytes.size())));
		if(!chain[0]) return "certificate that cannot be read\n";
		// The trust settings of a TRUSTED CERTIFICATE come after it and are no part of its fingerprint.
		const std::string_view own = std::string_view(bytes).substr(0, static_cast<std::size_t>(at - startOf(bytes)));
		const certificateCheck check(chain, "", {});
		return "certificate of " + check.subject() + "\n"
			+ "  issued by " + check.issuer() + "\n"
			+ "  valid from " + certificateCheck::date(check.validFrom()) + " to " + certificateCheck::date(check.validTo())
			+ ": " + check.expiryText() + "\n"
			+ "  names: " + briefList::of(check.names()) + "\n"
			+ "  key: " + keyKind(X509_get0_pubkey(chain[0].get())) + "\n"
			+ "  serial " + serialOf(chain[0].get()) + ", sha256 " + hash::ofText(own, "sha256") + "\n";
	}

	std::string requestLines(const std::string& bytes) {
		const unsigned char* at = startOf(bytes);
		const requestPointer request(d2i_X509_REQ(nullptr, &at, static_cast<long>(bytes.size())));
		if(!request) return "certificate request that cannot be read\n";
		const outputPointer output(BIO_new(BIO_s_mem()));
		X509_NAME_print_ex(output.get(), X509_REQ_get_subject_name(request.get()), 0, XN_FLAG_ONELINE & ~XN_FLAG_SPC_EQ);
		char* subject = nullptr;
		const long size = BIO_get_mem_data(output.get(), &subject);
		return "certificate request of " + std::string(subject, static_cast<std::size_t>(size)) + "\n"
			+ "  key: " + keyKind(X509_REQ_get0_pubkey(request.get())) + "\n";
	}

	std::string privateKeyLine(const pemBlock& block) {
		if(block.isEncrypted) return "private key, encrypted with a password\n";
		if(block.label == "OPENSSH PRIVATE KEY") return "private key in the format of OpenSSH, not shown\n";
		const unsigned char* at = startOf(block.bytes);
		const keyPointer key(d2i_AutoPrivateKey(nullptr, &at, static_cast<long>(block.bytes.size())));
		if(!key) return "private key that cannot be read\n";
		return "private key: " + keyKind(key.get()) + ", not shown\n";
	}

	std::string publicKeyLine(const pemBlock& block) {
		const unsigned char* at = startOf(block.bytes);
		const auto size = static_cast<long>(block.bytes.size());
		keyPointer key;
		if(block.label == PEM_STRING_RSA_PUBLIC) {
			key.reset(d2i_PublicKey(EVP_PKEY_RSA, nullptr, &at, size));
		} else {
			key.reset(d2i_PUBKEY(nullptr, &at, size));
		}
		if(!key) return "public key that cannot be read\n";
		return "public key: " + keyKind(key.get()) + "\n";
	}

	std::string linesOf(const pemBlock& block, int number) {
		if(block.isDamaged) {
			return "block " + std::to_string(number) + " (" + text::lower(block.label) + ") cannot be read: " + DAMAGE
				+ "\n";
		}
		if(block.isPgp) return text::lower(block.label) + ", which ft does not read (gpg --list-packets does)\n";
		if(text::endsWith(block.label, "PRIVATE KEY")) return privateKeyLine(block);
		if(text::endsWith(block.label, "PUBLIC KEY")) return publicKeyLine(block);
		if(text::endsWith(block.label, "CERTIFICATE REQUEST")) return requestLines(block.bytes);
		if(text::endsWith(block.label, "CERTIFICATE")) return certificateLines(block.bytes);
		const auto size = static_cast<long long>(block.bytes.size());
		return text::lower(block.label) + ", " + quantity::of(size, "byte", "bytes") + "\n";
	}
}

bool pemReport::isIn(const std::string& text) {
	return regex::matches(OPENING, text);
}

int pemReport::show(const std::string& text, const std::string& how) {
	const std::vector<pemBlock> blocks = blocksOf(text);
	if(blocks.empty()) fail("this is not valid pem");
	const auto count = static_cast<long long>(blocks.size());
	const long long damaged = std::ranges::count(blocks, true, &pemBlock::isDamaged);
	if(damaged == count) fail("this is not valid pem: " + DAMAGE);
	std::string counted = quantity::of(count, "block", "blocks");
	if(damaged > 0) counted += ", " + std::to_string(damaged) + " damaged";
	ftReport::verdict("decoded pem (" + how + "): " + counted);
	int number = 0;
	for(const pemBlock& block : blocks) {
		number++;
		const std::string lines = linesOf(block, number);
		ftReport::row(lines, lines);
	}
	ERR_clear_error();
	return FT_OK;
}
