#include "jsonErrorLocator.h"

#include "encoding.h"
#include "regex.h"

#include <algorithm>

namespace {
	const std::string NUMBER = "~\\G-?(?:0|[1-9]\\d*)(?:\\.\\d+)?(?:[eE][+-]?\\d+)?~";
	// A character past the first 65,536 is written as two escapes.
	const std::string FIRST_HALF = "~\\G\\\\u[dD][89abAB][0-9a-fA-F]{2}~";
	const std::string SECOND_HALF = "~\\G\\\\u[dD][c-fC-F][0-9a-fA-F]{2}~";
	const Strings LITERALS = {"true", "false", "null"};
	constexpr std::string_view ESCAPES = "\"\\/bfnrtu";
	// The first character after the control characters at the start of ASCII, and the one at its end.
	constexpr unsigned char FIRST_SHOWN = 0x20;
	constexpr unsigned char DELETE = 0x7F;

	jsonErrorLocator::problem problemAt(std::string_view text, std::size_t offset, const std::string& reason) {
		const std::string_view before = text.substr(0, offset);
		const std::size_t line = 1 + static_cast<std::size_t>(std::count(before.begin(), before.end(), '\n'));
		// A rfind that finds none is the largest number, which one more makes 0.
		const std::size_t lineStart = before.rfind('\n') + 1;
		return {offset, reason, line, encoding::length(before.substr(lineStart)) + 1, lineStart};
	}

	// Each reading function answers false once it has met an error, which is then in found.
	class grammarWalk {
	public:
		std::optional<jsonErrorLocator::problem> found;

		explicit grammarWalk(std::string_view text) : text(text) {}

		bool document() {
			space();
			if(at >= text.size()) return stop("no JSON value: the text is empty");
			do {
				if(!valueStart()) return false;
			} while(expectsValue);
			if(at < text.size()) return stop("more text after the JSON value ends: " + shownChar());
			return true;
		}

	private:
		std::string_view text;
		std::size_t at = 0;
		// The bracket that closes each object and array being read, so nesting takes no calls within calls.
		std::string closers;
		bool expectsValue = true;

		bool stopAt(std::size_t offset, const std::string& reason) {
			found = problemAt(text, offset, reason);
			return false;
		}

		bool stop(const std::string& reason) {
			return stopAt(at, reason);
		}

		// A scalar or an empty object or array, and every bracket that closes after it; or the opening of an object or
		// array that holds something, up to its first value.
		bool valueStart() {
			if(!isAt('{') && !isAt('[')) return scalar() && valueEnd();
			char closer = ']';
			if(isAt('{')) closer = '}';
			at++;
			space();
			if(isAt(closer)) {
				at++;
				return valueEnd();
			}
			closers += closer;
			return closer != '}' || key();
		}

		// What follows a value: the brackets that close, then a comma and the next value's place, or the end.
		bool valueEnd() {
			space();
			while(!closers.empty() && isAt(closers.back())) {
				closers.pop_back();
				at++;
				space();
			}
			expectsValue = !closers.empty();
			if(!expectsValue) return true;
			const char closer = closers.back();
			if(!isAt(',')) {
				std::string item = "an item";
				if(closer == '}') item = "a member";
				return stop(std::string("expected , or ") + closer + " after " + item + ", found " + shownChar());
			}
			const std::size_t comma = at;
			at++;
			space();
			if(isAt(closer)) return stopAt(comma, std::string("a trailing comma before ") + closer);
			return closer != '}' || key();
		}

		bool key() {
			if(!isAt('"')) return stop("expected a \"quoted\" key, found " + shownChar());
			if(!string()) return false;
			space();
			if(!isAt(':')) return stop("expected : after the key, found " + shownChar());
			at++;
			space();
			return true;
		}

		bool scalar() {
			if(isAt('"')) return string();
			if(isAt('-') || text::isDigits(peek())) return number();
			for(const std::string& literal : LITERALS) {
				if(!text.substr(at).starts_with(literal)) continue;
				at += literal.size();
				return true;
			}
			if(peek().empty()) return stop("the text ends where a value should be");
			if(isAt('\'')) return stop("a single quote: JSON strings take double quotes");
			return stop("expected a value, found " + shownChar());
		}

		bool string() {
			const std::size_t start = at;
			at++;
			while(at < text.size()) {
				if(text[at] == '"') {
					at++;
					return true;
				}
				if(static_cast<unsigned char>(text[at]) < FIRST_SHOWN) {
					return stop("a raw control character (a newline or tab) inside a string; write it as \\n or \\t");
				}
				if(text[at] == '\\' && !escape()) return false;
				at++;
			}
			return stopAt(start, "a string that never closes");
		}

		// A backslash and what follows it, up to the escape's last character.
		bool escape() {
			const std::string_view letter = text.substr(at + 1, 1);
			if(letter.empty() || ESCAPES.find(letter) == text::npos) {
				return stop("an unknown escape \\" + characterAt(at + 1));
			}
			at++;
			if(letter != "u") return true;
			const std::string_view digits = text.substr(at + 1, 4);
			if(digits.size() < 4 || !text::isHexDigits(digits)) return stop("\\u needs four hex digits");
			const std::size_t backslash = at - 1;
			at += 4;
			if(isHalf(backslash, SECOND_HALF)) {
				return stopAt(backslash, "\\u" + std::string(digits)
					+ " is the second half of a character without the first");
			}
			if(!isHalf(backslash, FIRST_HALF)) return true;
			if(!isHalf(at + 1, SECOND_HALF)) {
				return stopAt(backslash, "\\u" + std::string(digits)
					+ " is the first half of a character, and \\udc00 to \\udfff has to follow it");
			}
			at += 6;
			return true;
		}

		bool isHalf(std::size_t offset, const std::string& half) const {
			return regex::first(half, text, offset).has_value();
		}

		bool number() {
			const std::optional<regex::match> match = regex::first(NUMBER, text, at);
			if(!match) return stop("a malformed number");
			at = match->end();
			return true;
		}

		void space() {
			at = std::min(text.find_first_not_of(" \t\r\n", at), text.size());
		}

		std::string_view peek() const {
			return text.substr(at, 1);
		}

		bool isAt(char expected) const {
			return at < text.size() && text[at] == expected;
		}

		std::string shownChar() const {
			if(at >= text.size()) return "the end of the text";
			return "'" + characterAt(at) + "'";
		}

		// '' past the end; a control character or a byte that is not UTF-8 as \x01.
		std::string characterAt(std::size_t offset) const {
			if(offset >= text.size()) return "";
			const std::size_t length = encoding::characterLength(text, offset);
			const unsigned char byte = static_cast<unsigned char>(text[offset]);
			if(length == 0 || byte < FIRST_SHOWN || byte == DELETE) return text::format("\\x%02X", byte);
			return std::string(text.substr(offset, length));
		}
	};

	std::size_t validUtf8Length(std::string_view text) {
		std::size_t at = 0;
		while(at < text.size()) {
			const std::size_t length = encoding::characterLength(text, at);
			if(length == 0) break;
			at += length;
		}
		return at;
	}
}

std::optional<jsonErrorLocator::problem> jsonErrorLocator::find(std::string_view text) {
	grammarWalk walk(text);
	if(!walk.document()) return walk.found;
	const std::size_t valid = validUtf8Length(text);
	if(valid < text.size()) return problemAt(text, valid, "a byte that is not UTF-8");
	return std::nullopt;
}

std::string jsonErrorLocator::problem::text() const {
	return "line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + reason;
}

std::string jsonErrorLocator::explained(std::string_view text, const std::string& parserReason) {
	const std::optional<problem> found = find(text);
	if(!found) return parserReason;
	return found->text();
}
