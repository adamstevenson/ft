#include "hash.h"

#include "byteStream.h"
#include "fail.h"
#include "process.h"

#include <mutex>
#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {
	// While OpenSSL looks up a method or draws random bytes, which it does under locks that all threads share.
	using librariesHeld = std::lock_guard<std::recursive_mutex>;
}

void hash::digest::release::operator()(evp_md_ctx_st* used) const {
	EVP_MD_CTX_free(used);
}

hash::digest::digest(const std::string& algorithm) : context(EVP_MD_CTX_new()) {
	const librariesHeld held(process::sharedState());
	const EVP_MD* method = EVP_get_digestbyname(algorithm.c_str());
	if(method == nullptr) fail("no checksum named " + algorithm);
	if(EVP_DigestInit_ex(context.get(), method, nullptr) != 1) {
		fail("OpenSSL cannot compute " + algorithm + " with its settings");
	}
}

void hash::digest::add(std::string_view bytes) {
	if(EVP_DigestUpdate(context.get(), bytes.data(), bytes.size()) != 1) fail("OpenSSL failed to compute a checksum");
}

std::string hash::digest::hex() {
	unsigned char sum[EVP_MAX_MD_SIZE];
	unsigned length = 0;
	if(EVP_DigestFinal_ex(context.get(), sum, &length) != 1) fail("OpenSSL failed to compute a checksum");
	return hexOf(std::string_view(reinterpret_cast<const char*>(sum), length));
}

std::string hash::ofText(std::string_view text, const std::string& algorithm) {
	digest sum(algorithm);
	sum.add(text);
	return sum.hex();
}

std::optional<std::string> hash::ofFile(const std::string& path, const std::string& algorithm) {
	const std::unique_ptr<byteStream> stream = byteStream::ofFile(path);
	if(!stream) return std::nullopt;
	digest sum(algorithm);
	while(true) {
		const std::string_view bytes = stream->chunk();
		if(bytes.empty()) break;
		sum.add(bytes);
	}
	if(!stream->isSound()) return std::nullopt;
	return sum.hex();
}

std::string hash::randomHex(std::size_t bytes) {
	std::string random(bytes, '\0');
	const librariesHeld held(process::sharedState());
	if(RAND_bytes(reinterpret_cast<unsigned char*>(random.data()), static_cast<int>(bytes)) != 1) {
		fail("no random bytes to be had");
	}
	return hexOf(random);
}

std::string hash::hexOf(std::string_view bytes) {
	constexpr char digits[] = "0123456789abcdef";
	std::string hex;
	hex.reserve(bytes.size() * 2);
	for(const char byte : bytes) {
		const unsigned char value = static_cast<unsigned char>(byte);
		hex += digits[value >> 4];
		hex += digits[value & 0x0F];
	}
	return hex;
}
