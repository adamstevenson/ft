#include "encoding.h"
#include "json.h"
#include "regex.h"
#include "text.h"
#include "textCodec.h"

#include <array>

namespace {
	const std::string JSON_ESCAPE = R"(~\\(?:u[0-9a-fA-F]{4}|[nrt"\\/])~)";
	// A backslash and a digit are in many a path, so octal needs two in a row, as every character outside ASCII has.
	const std::string ESCAPES = R"(~\\x[0-9a-fA-F]{2}|\\u\{[0-9a-fA-F]+\}|\\U[0-9a-fA-F]{8})"
		R"(|(?:\\[0-3][0-7]{2}){2}~)";
	constexpr char32_t HIGHEST_CODE_POINT = 0x10FFFF;

	// One text in quotes, not two with something between them. A loop, as PCRE gives up on a long text of parts that
	// repeat; so are the names of characters.
	bool isQuoted(std::string_view text) {
		if(!text.starts_with('"') && !text.starts_with('\'')) return false;
		const std::size_t size = text.size();
		std::size_t at = 1;
		while(at < size && text[at] != text[0]) {
			if(text[at] == '\\') at++;
			at++;
		}
		return at + 1 == size;
	}

	// "U+0048 U+0069".
	bool isNamedCharacters(std::string_view text) {
		constexpr std::size_t FEWEST_DIGITS = 4;
		constexpr std::size_t MOST_DIGITS = 6;
		if(text.empty()) return false;
		while(!text.empty()) {
			if(!text.starts_with("U+")) return false;
			text.remove_prefix(2);
			const std::size_t digits = text::leadingRun(text, "0123456789abcdefABCDEF");
			if(digits < FEWEST_DIGITS || digits > MOST_DIGITS) return false;
			text.remove_prefix(digits);
			text.remove_prefix(text::leadingRun(text, ", \t\n\v\f\r"));
		}
		return true;
	}

	bool isHighSurrogate(char32_t unit) {
		return unit >= 0xD800 && unit <= 0xDBFF;
	}

	bool isLowSurrogate(char32_t unit) {
		return unit >= 0xDC00 && unit <= 0xDFFF;
	}

	// A whole object or list, not a value alone.
	bool isJsonDocument(const std::string& text) {
		const Json::Parsed parsed = Json::parse(text);
		return parsed.isValid() && (parsed.value.isObject() || parsed.value.isList());
	}

	// What a JSON string literal says, its quotes optional; a document holds its escapes in place, so it stays as it is.
	std::optional<std::string> jsonString(const std::string& text) {
		if(isJsonDocument(text)) return text;
		std::string literal = text;
		if(!text::startsWith(text, "\"")) literal = "\"" + text + "\"";
		const Json::Parsed parsed = Json::parse(literal);
		if(!parsed.isValid() || !parsed.value.isText()) return std::nullopt;
		return parsed.value.text();
	}

	bool isJson(const std::string& text) {
		const bool isLiteral = text::startsWith(text, "\"") && isQuoted(text);
		return (isLiteral || regex::matches(JSON_ESCAPE, text)) && jsonString(text).has_value();
	}

	struct shortEscape {
		char letter;
		char byte;
	};

	constexpr std::array<shortEscape, 13> SHORT_ESCAPES = {{{'n', '\n'}, {'t', '\t'}, {'r', '\r'}, {'a', '\a'},
		{'b', '\b'}, {'f', '\f'}, {'v', '\v'}, {'e', '\x1b'}, {'\\', '\\'}, {'"', '"'}, {'\'', '\''}, {'/', '/'}, {'`', '`'}}};

	// The escapes of C, JavaScript, Python, PHP, Rust and the shell's $'...'. What is none of them stays as it is.
	class escapedText {
	public:
		explicit escapedText(std::string_view text) : rest(text) {}

		std::string decoded() {
			std::string plain;
			while(!rest.empty()) {
				const std::size_t literal = std::min(rest.find('\\'), rest.size());
				plain += rest.substr(0, literal);
				rest.remove_prefix(literal);
				if(!rest.empty()) plain += takeEscape();
			}
			return plain;
		}

	private:
		std::string_view rest;

		std::string take(std::size_t length) {
			const std::string taken(rest.substr(0, length));
			rest.remove_prefix(taken.size());
			return taken;
		}

		// rest starts with a backslash.
		std::string takeEscape() {
			if(rest.size() == 1) return take(1);
			const char letter = rest[1];
			if(letter == '\n') {
				take(2);
				return "";
			}
			if(letter == 'x') return takeByte();
			if(letter == 'u' || letter == 'U') return takeCharacter();
			if(letter >= '0' && letter <= '7') return takeOctal();
			for(const auto& [known, byte] : SHORT_ESCAPES) {
				if(known != letter) continue;
				take(2);
				return std::string(1, byte);
			}
			return take(2);
		}

		std::string takeByte() {
			if(rest.substr(2, 1) == "{") return takeBraced();
			const std::size_t digits = text::leadingRun(rest.substr(2, 2), "0123456789abcdefABCDEF");
			if(digits == 0) return take(2);
			take(2);
			return std::string(1, static_cast<char>(std::stoi(take(digits), nullptr, 16)));
		}

		std::string takeOctal() {
			take(1);
			const std::size_t digits = text::leadingRun(rest.substr(0, 3), "01234567");
			return std::string(1, static_cast<char>(std::stoi(take(digits), nullptr, 8)));
		}

		std::string takeCharacter() {
			if(rest.substr(2, 1) == "{") return takeBraced();
			std::size_t width = 4;
			if(rest[1] == 'U') width = 8;
			const std::optional<char32_t> unit = unitAt(0, width);
			if(!unit) return take(2);
			const std::optional<char32_t> second = unitAt(2 + width, width);
			if(isHighSurrogate(*unit) && second && isLowSurrogate(*second)) {
				take(2 * (2 + width));
				return encoding::characterFor(0x10000 + ((*unit - 0xD800) << 10) + (*second - 0xDC00));
			}
			if(!isCharacter(*unit)) return take(2 + width);
			take(2 + width);
			return encoding::characterFor(*unit);
		}

		// \u{1F600} and \x{1F600}.
		std::string takeBraced() {
			constexpr std::size_t MOST_DIGITS = 6;
			const std::size_t digits = text::leadingRun(rest.substr(3), "0123456789abcdefABCDEF");
			if(digits == 0 || digits > MOST_DIGITS || rest.substr(3 + digits, 1) != "}") return take(2);
			const char32_t code = codeOf(rest.substr(3, digits));
			const std::string written = take(4 + digits);
			if(!isCharacter(code)) return written;
			return encoding::characterFor(code);
		}

		// The number of a \u or \U escape at this offset.
		std::optional<char32_t> unitAt(std::size_t at, std::size_t width) const {
			if(rest.size() < at + 2 + width || rest[at] != '\\' || rest[at + 1] != rest[1]) return std::nullopt;
			const std::string_view digits = rest.substr(at + 2, width);
			if(!text::isHexDigits(digits)) return std::nullopt;
			return codeOf(digits);
		}

		static char32_t codeOf(std::string_view digits) {
			return static_cast<char32_t>(std::stoul(std::string(digits), nullptr, 16));
		}

		static bool isCharacter(char32_t code) {
			return code <= HIGHEST_CODE_POINT && !isHighSurrogate(code) && !isLowSurrogate(code);
		}
	};

	std::string namedCharacters(std::string_view text) {
		return regex::replaceEach("~U\\+([0-9A-Fa-f]+)[\\s,]*~", [](const regex::match& name) {
			return escapedText("\\u{" + name[1] + "}").decoded();
		}, text);
	}

	// The blanks around names and around a text in quotes go with them, as a file ends in a newline.
	std::optional<std::string> unescaped(const std::string& text) {
		const std::string_view inner = text::trimmed(text);
		if(isNamedCharacters(inner)) return namedCharacters(inner);
		if(isQuoted(inner)) return escapedText(inner.substr(1, inner.size() - 2)).decoded();
		return escapedText(text).decoded();
	}

	bool isEscaped(const std::string& text) {
		return regex::matches(ESCAPES, text) || isNamedCharacters(text);
	}

	std::string unitEscape(char32_t unit) {
		return text::format("\\u%04x", static_cast<unsigned>(unit));
	}

	std::string escapedCharacter(char32_t code) {
		if(code < 0x10000) return unitEscape(code);
		const char32_t offset = code - 0x10000;
		return unitEscape(0xD800 + (offset >> 10)) + unitEscape(0xDC00 + (offset & 0x3FF));
	}

	std::string escapedByte(char byte) {
		if(byte == '\\') return "\\\\";
		if(byte == '\n') return "\\n";
		if(byte == '\t') return "\\t";
		if(byte == '\r') return "\\r";
		if(byte >= ' ' && byte <= '~') return std::string(1, byte);
		return text::format("\\x%02x", static_cast<unsigned>(static_cast<unsigned char>(byte)));
	}

	// The start of a text that would lose its quotes, or be read as names of characters, as an escape.
	std::string withoutOtherMeaning(std::string written) {
		const std::string_view inner = text::trimmed(written);
		const std::size_t start = written.find_first_not_of(' ');
		if(isQuoted(inner)) return written.insert(start, "\\");
		if(isNamedCharacters(inner)) return written.replace(start, 1, "\\x55");
		return written;
	}

	// ASCII, with \u for the characters outside it, a pair past U+FFFF, and \x for bytes that are no character.
	std::string escaped(const std::string& bytes) {
		std::string written;
		const std::size_t size = bytes.size();
		std::size_t at = 0;
		while(at < size) {
			const std::size_t length = encoding::characterLength(bytes, at);
			if(length > 1) {
				written += escapedCharacter(encoding::codePointAt(bytes, at));
				at += length;
			} else {
				written += escapedByte(bytes[at]);
				at++;
			}
		}
		return withoutOtherMeaning(std::move(written));
	}

	std::string rotated(const std::string& text) {
		constexpr std::string_view LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZABCDEFGHIJKLMabcdefghijklmnopqrstuvwxyzabcdefghijklm";
		std::string turned = text;
		for(char& character : turned) {
			const std::size_t place = LETTERS.find(character);
			if(place != text::npos) character = LETTERS[place + 13];
		}
		return turned;
	}
}

textCodecs codecsOf::strings() {
	return {
		{"json", isJson, jsonString, [](const std::string& text) { return Json(text).encoded(Json::PLAIN); }},
		{"escapes", isEscaped, unescaped, escaped, true},
		{"rot13", nullptr, rotated, rotated, true},
	};
}
