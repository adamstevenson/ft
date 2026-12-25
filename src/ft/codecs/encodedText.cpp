#include "encodedText.h"

#include "encoding.h"
#include "fail.h"
#include "regex.h"
#include "textCodec.h"

namespace {
	const std::string CONTROL = "~[\\x00-\\x08\\x0B\\x0C\\x0E-\\x1F\\x7F]~";

	const textCodecs& allCodecs() {
		static const textCodecs codecs = [] {
			textCodecs joined;
			for(const auto& group : {codecsOf::bases, codecsOf::digits, codecsOf::web, codecsOf::strings, codecsOf::mail,
				codecsOf::documents, codecsOf::compressed}) {
				const textCodecs codecs = group();
				joined.insert(joined.end(), codecs.begin(), codecs.end());
			}
			return joined;
		}();
		return codecs;
	}

	const textCodec& codecCalled(const std::string& name) {
		for(const textCodec& codec : allCodecs()) {
			if(codec.name == name) return codec;
		}
		fail("there is no format " + name);
	}

	// What the codec reads of a text.
	std::string readBy(const textCodec& codec, const std::string& text) {
		if(codec.isExact) return text;
		return text::trim(text);
	}

	std::string whatHolds(const std::string& format) {
		if(format == "form") return "it takes a JSON object of names and values";
		if(format == "punycode") {
			return "it takes UTF-8 text with no capitals outside ASCII, each part of a name at most 63 bytes when "
				"encoded";
		}
		return "it takes UTF-8 text";
	}

	// The format with the strictest shape first, so that a text that fits several is taken for the least likely accident.
	const Strings ORDER_OF_DETECTION = {"data", "mime", "uuencode", "ascii85", "php", "json", "binary", "hex",
		"escapes", "form", "html", "url", "qp", "punycode", "decimal", "base64url", "base32", "base64", "base58"};
}

Strings encodedText::formats() {
	Strings names;
	for(const textCodec& codec : allCodecs()) names.push_back(codec.name);
	return names;
}

Strings encodedText::encodings() {
	Strings names;
	for(const textCodec& codec : allCodecs()) {
		if(codec.encoded) names.push_back(codec.name);
	}
	return names;
}

std::string encodedText::detect(const std::string& text) {
	for(const textCodec& codec : codecsOf::compressed()) {
		if(codec.fits(text)) return codec.name;
	}
	// Blanks around a text tell nothing of its format, also where they are a part of it.
	const std::string inner = text::trim(text);
	for(const std::string& name : ORDER_OF_DETECTION) {
		if(codecCalled(name).fits(inner)) return name;
	}
	return "";
}

std::string encodedText::decode(const std::string& text, const std::string& format) {
	const textCodec& codec = codecCalled(format);
	std::optional<std::string> bytes = codec.decoded(readBy(codec, text));
	if(!bytes) fail("this is not valid " + format);
	return std::move(*bytes);
}

std::string encodedText::encode(const std::string& bytes, const std::string& format) {
	std::optional<std::string> encoded = codecCalled(format).encoded(bytes);
	if(!encoded) fail(format + " cannot hold this: " + whatHolds(format));
	return std::move(*encoded);
}

bool encodedText::isText(std::string_view bytes) {
	return encoding::isUtf8(bytes) && !regex::matches(CONTROL, bytes);
}
