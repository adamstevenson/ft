#include "pastedJson.h"

#include "jsonDocument.h"
#include "text.h"

namespace {
	bool isControl(char letter) {
		return static_cast<unsigned char>(letter) < 0x20;
	}

	// A control character behind a backslash is no escape of JSON's, and what was meant by it is not guessed: it stays,
	// and the text stays unreadable.
	std::string withEscapedControls(const std::string& json) {
		std::string escaped;
		bool isInLiteral = false;
		bool isAfterBackslash = false;
		for(const char letter : json) {
			if(isInLiteral && isControl(letter) && !isAfterBackslash) {
				escaped += text::format("\\u%04x", static_cast<unsigned>(letter));
				continue;
			}
			if(letter == '"' && !isAfterBackslash) isInLiteral = !isInLiteral;
			isAfterBackslash = isInLiteral && letter == '\\' && !isAfterBackslash;
			escaped += letter;
		}
		return escaped;
	}

	// Null for a text that is no JSON, for one that holds neither a map nor a list, and for one that would lose a value.
	Json groupIn(const std::string& json) {
		const Json value = Json::parse(json).value;
		if(!value.isList() && !value.isObject()) return {};
		if(jsonDocument::parse(json).hadRepeatedKey()) return {};
		return value;
	}
}

Json pastedJson::decoded(const std::string& json) {
	const Json group = groupIn(json);
	if(!group.isNull()) return group;
	return groupIn(withEscapedControls(json));
}

Json pastedJson::orDecoded(const Json& value) {
	if(!value.isText()) return value;
	const Json held = decoded(value.text());
	if(held.isNull()) return value;
	return held;
}

Json pastedJson::filesRunTogether(const std::string& file, const Json& given) {
	if(!given.isText() || !text::startsWith(text::trim(given.text()), "[")) return {};
	if(!decoded(given.text()).isNull()) return {};
	const std::string opened = "{" + Json(file).plain() + ": " + given.text();
	for(const std::string& closed : {opened + "}", opened}) {
		const Json held = decoded(closed);
		if(held.size() > 1) return held;
	}
	return {};
}
