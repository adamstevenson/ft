#pragma once
#include "byteCodec.h"
#include "text.h"

#include <string>
#include <string_view>
#include <vector>

// The body of an HTTP answer, unpacked as it arrives.
class unpackedBody {
public:
	// The values of its Content-Encoding headers, in order. The body may take up to so many bytes.
	unpackedBody(const Strings& contentEncodings, std::size_t most);

	// False once it takes no more, for problem() or because the body is too long.
	bool take(std::string_view bytes);
	// To be called after the last byte: a compressed body has to be at its end then.
	void finish();
	// Why the body is not whole, '' as long as it is sound.
	const std::string& problem() const { return reason; }
	// The encoding the body is still in, as it is none that is read here; '' for a body unpacked whole.
	const std::string& unreadEncoding() const { return unread; }
	// What was unpacked, also of a body with a problem. Nothing is left of it here.
	std::string release() { return std::move(text); }

private:
	struct decoder {
		byteCodecs::made codec;
		std::string room;
		std::size_t made = 0;
		bool isDone = false;
	};

	// In the order the bytes pass them.
	std::vector<decoder> decoders;
	std::size_t most;
	std::string text;
	std::string reason;
	std::string unread;

	void addDecoder(const std::string& encoding);
	bool pass(std::size_t place, std::string_view bytes, bool isLast);
	bool keep(std::string_view bytes);
};
