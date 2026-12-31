#include "documentText.h"

#include "encodedText.h"
#include "encoding.h"
#include "fail.h"
#include "hash.h"
#include "regex.h"
#include "textCodec.h"

#include <cmath>

Json documentText::ofText(std::string_view text) {
	if(encoding::isUtf8(text)) return std::string(text);
	return inHex(text);
}

Json documentText::ofBytes(std::string_view bytes) {
	if(encodedText::isText(bytes)) return std::string(bytes);
	return inHex(bytes);
}

Json documentText::inHex(std::string_view bytes) {
	return "0x" + hash::hexOf(bytes);
}

Json documentText::ofReal(double number) {
	if(std::isnan(number)) return "NaN";
	if(std::isinf(number) && number > 0) return "Infinity";
	if(std::isinf(number)) return "-Infinity";
	return number;
}

Json documentText::ofUnsigned(std::uint64_t number) {
	if(number > static_cast<std::uint64_t>(INT64_MAX)) return Json::bigNumber(std::to_string(number));
	return static_cast<long long>(number);
}

std::string documentText::keyOf(const Json& key) {
	if(key.isText()) return key.text();
	std::optional<std::string> name = encoded(key);
	if(!name) fail("a key of this document cannot be written as JSON");
	return std::move(*name);
}

std::optional<std::string> documentText::encoded(const Json& document) {
	return document.encoded({.bareSlashes = true, .bareUnicode = true, .keepsZeroFraction = true});
}

textCodecs codecsOf::documents() {
	const std::string phpStart = "~^(?:[asOCE]:\\d+:|[bid]:[-+.\\dEINF]+;)~";
	return {
		{"php", [phpStart](const std::string& text) {
			return regex::matches(phpStart, text) && serialized::phpAsJson(text).has_value();
		}, serialized::phpAsJson, nullptr},
		{"msgpack", nullptr, serialized::msgpackAsJson, nullptr, true},
		{"cbor", nullptr, serialized::cborAsJson, nullptr, true},
	};
}
