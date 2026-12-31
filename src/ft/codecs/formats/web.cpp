#include "base64.h"
#include "encodedText.h"
#include "htmlText.h"
#include "json.h"
#include "punycode.h"
#include "regex.h"
#include "text.h"
#include "textCodec.h"
#include "urlParts.h"

#include <algorithm>
#include <array>

namespace {
	const std::string URL = "~%[0-9A-Fa-f]{2}~";
	const std::string ENTITY = "~&(?:#\\d|#[xX][0-9a-fA-F]|[A-Za-z][A-Za-z0-9]*;)~";
	// Blanks may stand before a parameter, as in a Content-Type, and nowhere else, so that a sentence is no URI.
	const std::string DATA_URI = "~^data:((?:[^,;\\s]++|;(?:[ \\t]++(?=base64,|[^,;=\\s]++=))?+)*+),(.*)$~si";
	const std::string IN_BASE64 = "~;[ \\t]*base64$~i";
	const std::string WHOLE_URL = "~^\\s*+[a-z][a-z0-9+.-]*+://\\S*+\\s*+$~i";
	constexpr const char* BASE64_MARK = ";base64";

	struct signature {
		std::string_view start;
		const char* mediaType;
	};

	constexpr std::array<signature, 11> SIGNATURES = {{
		{"\x89PNG\r\n", "image/png"}, {"\xFF\xD8\xFF", "image/jpeg"}, {"GIF8", "image/gif"}, {"<svg", "image/svg+xml"},
		{"%PDF-", "application/pdf"}, {"wOF2", "font/woff2"}, {"wOFF", "font/woff"}, {"PK\x03\x04", "application/zip"},
		{"\x1f\x8b", "application/gzip"}, {std::string_view("\0\0\1\0", 4), "image/x-icon"}, {"OggS", "audio/ogg"},
	}};

	std::string mediaTypeOf(const std::string& bytes) {
		if(text::startsWith(bytes, "RIFF") && text::part(bytes, 8, 4) == "WEBP") return "image/webp";
		for(const signature& known : SIGNATURES) {
			if(text::startsWith(bytes, known.start)) return known.mediaType;
		}
		if(encodedText::isText(bytes)) return "text/plain;charset=utf-8";
		return "application/octet-stream";
	}

	// Outside a form a + is a plus.
	std::string percentDecoded(const std::string& text) {
		return urlText::decoded(text::replace("+", "%2B", text));
	}

	// In a whole url a + is a blank only between its ? and its #. A part of one does not tell where it was, so there it
	// always is.
	std::string urlDecoded(const std::string& text) {
		if(!regex::matches(WHOLE_URL, text)) return urlText::decoded(text);
		const std::size_t fragment = std::min(text.find('#'), text.size());
		const std::size_t query = std::min(text.find('?'), fragment);
		return percentDecoded(text.substr(0, query)) + urlText::decoded(text.substr(query, fragment - query))
			+ percentDecoded(text.substr(fragment));
	}

	std::optional<std::string> dataBytes(const std::string& text) {
		const std::optional<regex::match> uri = regex::first(DATA_URI, text);
		if(!uri) return std::nullopt;
		const std::string content = percentDecoded((*uri)[2]);
		if(regex::matches(IN_BASE64, (*uri)[1])) return base64::decoded(content);
		return content;
	}

	std::string dataUri(const std::string& bytes) {
		return "data:" + mediaTypeOf(bytes) + BASE64_MARK + "," + base64::encoded(bytes);
	}

	// "name=value", or a name alone.
	bool isField(std::string_view field) {
		const auto isOfName = [](char byte) { return text::isWordByte(byte) || text::contains(".[]%+*-", {&byte, 1}); };
		const auto end = std::ranges::find_if_not(field, isOfName);
		const std::string_view value(end, field.end());
		if(end == field.begin()) return false;
		return value.empty() || (value[0] == '=' && value.find_first_of("= \t\n\v\f\r", 1) == text::npos);
	}

	// Two fields or more, the first one with a value. A loop, as PCRE gives up on a long text of parts that repeat.
	bool isForm(const std::string& text) {
		std::string_view rest = text;
		if(rest.starts_with('?')) rest.remove_prefix(1);
		std::size_t end = rest.find('&');
		if(end == text::npos || !text::contains(rest.substr(0, end), "=")) return false;
		while(end != text::npos) {
			if(!isField(rest.substr(0, end))) return false;
			rest.remove_prefix(end + 1);
			end = rest.find('&');
		}
		return isField(rest);
	}

	// A name given more than once holds a list.
	void addField(Json& fields, const std::string& name, const std::string& value) {
		if(!fields.has(name)) {
			fields[name] = value;
			return;
		}
		Json& held = fields[name];
		if(!held.isList()) held = Json::list({held});
		held.push(value);
	}

	std::optional<std::string> formFields(const std::string& text) {
		Json fields = Json::object();
		for(const std::string& pair : text::split("&", text::trimLeft(text, "?"))) {
			if(pair.empty()) continue;
			const Strings parts = text::split("=", pair, 2);
			std::string value;
			if(parts.size() > 1) value = urlText::decoded(parts[1]);
			addField(fields, urlText::decoded(parts[0]), value);
		}
		return fields.encoded(Json::PLAIN);
	}

	std::string formValue(const Json& value) {
		if(value.isNull()) return "";
		if(value.isText()) return urlText::encoded(value.textView());
		return urlText::encoded(value.plain());
	}

	std::optional<std::string> formOf(const std::string& json) {
		const Json::Parsed parsed = Json::parseAsWritten(json);
		if(!parsed.isValid() || !parsed.value.isObject()) return std::nullopt;
		Strings pairs;
		for(const auto& [name, value] : parsed.value.fields()) {
			const std::string opening = urlText::encoded(name) + "=";
			if(!value.isList()) pairs.push_back(opening + formValue(value));
			for(const Json& item : value.items()) pairs.push_back(opening + formValue(item));
		}
		return text::join("&", pairs);
	}

	std::string escapedHtml(const std::string& text) {
		std::string escaped;
		for(const char character : text) {
			switch(character) {
				case '&': escaped += "&amp;"; break;
				case '<': escaped += "&lt;"; break;
				case '>': escaped += "&gt;"; break;
				case '"': escaped += "&quot;"; break;
				case '\'': escaped += "&#39;"; break;
				default: escaped += character;
			}
		}
		return escaped;
	}
}

textCodecs codecsOf::web() {
	return {
		{"url", [](const std::string& text) { return regex::matches(URL, text); }, urlDecoded, urlText::encoded, true},
		{"form", isForm, formFields, formOf},
		{"html", [](const std::string& text) { return regex::matches(ENTITY, text) && htmlText::decoded(text) != text; },
			htmlText::decoded, escapedHtml, true},
		{"punycode", punycode::isIn, punycode::decoded, punycode::encoded, true},
		{"data", [](const std::string& text) { return regex::matches(DATA_URI, text); }, dataBytes, dataUri},
	};
}
