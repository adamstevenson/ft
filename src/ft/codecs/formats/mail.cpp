#include "base64.h"
#include "encodedText.h"
#include "encoding.h"
#include "regex.h"
#include "text.h"
#include "textCodec.h"

#include <algorithm>
#include <utility>

namespace {
	// A = that quoted-printable text cannot hold.
	const std::string BARE_EQUALS = "~=(?![0-9A-F]{2}|[ \\t]*\\r?\\n)~";
	// What no setting or URL has, where = and two digits are common: a line cut at its full length, a character outside
	// ASCII, a = before more text, and the blank after a sentence at the end of a line.
	const std::string QUOTED_PRINTABLE = "~^[^\\n]{50,}=\\r?\\n|=[89A-F][0-9A-F]=[89A-F][0-9A-F]|=3D[\"'\\w]| =3D |"
		"[,.:;!?]=(?:20|09)\\r?$~m";
	// "=?UTF-8?B?w6k=?=", with the language some programs add to the charset.
	const std::string ENCODED_WORD = "~=\\?([^?*\\s]+)(?:\\*[^?\\s]*)?\\?([BbQq])\\?([^?\\s]*)\\?=~";
	// The blanks between two encoded words are not a part of the text.
	const std::string BETWEEN_WORDS = "~(\\?=)\\s+(?==\\?[^?\\s]+\\?[BbQq]\\?)~";
	const std::string UUENCODED = "~^begin [0-7]{3,4} [^\\n]+\\n~";
	constexpr std::string_view UPPER_HEX = "0123456789ABCDEF";
	constexpr std::size_t LONGEST_LINE = 76;

	std::string hexOfByte(char byte) {
		const auto value = static_cast<unsigned char>(byte);
		return {'=', UPPER_HEX[value >> 4], UPPER_HEX[value & 15]};
	}

	// The bytes a = at the end of a line takes with it: blanks and the line break, or 0 when it ends no line.
	std::size_t softBreakLength(std::string_view fromEquals) {
		const std::size_t end = 1 + text::leadingRun(fromEquals.substr(1), " \t");
		if(end == fromEquals.size()) return end;
		if(text::startsWith(fromEquals.substr(end), "\r\n")) return end + 2;
		if(fromEquals[end] == '\r' || fromEquals[end] == '\n') return end + 1;
		return 0;
	}

	std::string quotedPrintableBytes(const std::string& given) {
		const std::string_view text = given;
		std::string bytes;
		const std::size_t length = text.size();
		std::size_t at = 0;
		while(at < length) {
			const std::string_view digits = text.substr(at).substr(1, 2);
			std::size_t taken = 1;
			if(text[at] != '=') {
				bytes += text[at];
			} else if(digits.size() == 2 && text::isHexDigits(digits)) {
				bytes += static_cast<char>(std::stoi(std::string(digits), nullptr, 16));
				taken = 3;
			} else if(const std::size_t lineBreak = softBreakLength(text.substr(at))) {
				taken = lineBreak;
			} else {
				bytes += '=';
			}
			at += taken;
		}
		return bytes;
	}

	// Line breaks stay; a blank before one is written out, as mail programs drop it.
	std::string quotedPrintableOf(const std::string& bytes) {
		std::string encoded;
		std::size_t width = 0;
		const std::size_t size = bytes.size();
		for(std::size_t at = 0; at < size; at++) {
			const char byte = bytes[at];
			if(byte == '\n' || (byte == '\r' && at + 1 < size && bytes[at + 1] == '\n')) {
				encoded += byte;
				width = 0;
				continue;
			}
			const bool endsLine = at + 1 == size || bytes[at + 1] == '\n' || bytes[at + 1] == '\r';
			const bool isPlain = (byte > ' ' && byte <= '~' && byte != '=') || ((byte == ' ' || byte == '\t') && !endsLine);
			std::string written(1, byte);
			if(!isPlain) written = hexOfByte(byte);
			if(width + written.size() >= LONGEST_LINE) {
				encoded += "=\n";
				width = 0;
			}
			encoded += written;
			width += written.size();
		}
		return encoded;
	}

	bool isQuotedPrintable(const std::string& text) {
		return regex::matches(QUOTED_PRINTABLE, text) && !regex::matches(BARE_EQUALS, text)
			&& encodedText::isText(quotedPrintableBytes(text));
	}

	// Nothing for a word that is broken.
	std::optional<std::string> wordBytes(const regex::match& word) {
		if(text::lower(word[2]) == "b") return base64::decoded(word[3]);
		return quotedPrintableBytes(text::replace("_", " ", word[3]));
	}

	// Encoded words of one charset with nothing between them. Many programs cut a text into words by its bytes, in the
	// middle of a character, so they are converted together.
	struct wordRun {
		std::string charset;
		std::string bytes;
		std::string written;

		// As it is written in a charset not known here.
		std::string text() const {
			const std::string read = encoding::converted(bytes, "UTF-8", charset).value_or("");
			if(read.empty()) return written;
			return read;
		}
	};

	std::optional<std::string> headerText(const std::string& text) {
		if(!regex::matches(ENCODED_WORD, text)) return std::nullopt;
		const std::string joined = regex::replace(BETWEEN_WORDS, "$1", text);
		std::string read;
		wordRun run;
		std::size_t at = 0;
		for(const regex::match& word : regex::all(ENCODED_WORD, joined)) {
			const std::string between = joined.substr(at, static_cast<std::size_t>(word.offset()) - at);
			const std::string charset = text::lower(word[1]);
			const std::optional<std::string> bytes = wordBytes(word);
			if(!bytes || !between.empty() || charset != run.charset) {
				read += run.text() + between;
				run = {charset, "", ""};
			}
			run.bytes += bytes.value_or("");
			run.written += word[0];
			if(!bytes) read += std::exchange(run, {}).written;
			at = word.end();
		}
		return read + run.text() + joined.substr(at);
	}

	// Words of whole characters, none longer than the 75 characters a word may have.
	std::optional<std::string> encodedWords(const std::string& text) {
		constexpr std::size_t MOST_BYTES = 45;
		if(!encoding::isUtf8(text)) return std::nullopt;
		Strings words;
		std::string held;
		const std::size_t size = text.size();
		std::size_t at = 0;
		while(at < size) {
			const std::size_t length = encoding::characterLength(text, at);
			if(held.size() + length > MOST_BYTES) words.push_back(std::exchange(held, ""));
			held.append(text, at, length);
			at += length;
		}
		if(!held.empty()) words.push_back(held);
		for(std::string& word : words) word = "=?UTF-8?B?" + base64::encoded(word) + "?=";
		return text::join("\n ", words);
	}

	// Six bits as a character from the blank on, which most programs write as a backquote.
	char sixBitCharacter(int bits) {
		if(bits == 0) return '`';
		return static_cast<char>(' ' + bits);
	}

	std::optional<std::string> uuLineBytes(std::string_view line) {
		constexpr int SIX_BITS = 63;
		const auto bitsAt = [line](std::size_t at) {
			if(at >= line.size()) return 0;
			return (line[at] - ' ') & SIX_BITS;
		};
		const auto length = static_cast<std::size_t>(bitsAt(0));
		std::string bytes;
		for(std::size_t at = 1; bytes.size() < length; at += 4) {
			if(at >= line.size()) return std::nullopt;
			const int group = bitsAt(at) << 18 | bitsAt(at + 1) << 12 | bitsAt(at + 2) << 6 | bitsAt(at + 3);
			for(const int shift : {16, 8, 0}) bytes += static_cast<char>(group >> shift & 0xFF);
		}
		bytes.resize(length);
		return bytes;
	}

	std::optional<std::string> uudecoded(const std::string& text) {
		if(!regex::matches(UUENCODED, text)) return std::nullopt;
		Strings lines = text::split("\n", text);
		lines.erase(lines.begin());
		std::string bytes;
		for(const std::string& written : lines) {
			const std::string line = text::trimRight(written, "\r");
			if(line == "end") return bytes;
			const std::optional<std::string> held = uuLineBytes(line);
			if(!held) return std::nullopt;
			bytes += *held;
		}
		return std::nullopt;
	}

	std::string uuencoded(const std::string& bytes) {
		constexpr std::size_t LINE_BYTES = 45;
		std::string encoded = "begin 644 data\n";
		for(std::string_view rest = bytes; !rest.empty(); rest.remove_prefix(std::min(LINE_BYTES, rest.size()))) {
			std::string line(rest.substr(0, LINE_BYTES));
			encoded += sixBitCharacter(static_cast<int>(line.size()));
			line.append((3 - line.size() % 3) % 3, '\0');
			const std::size_t length = line.size();
			for(std::size_t at = 0; at < length; at += 3) {
				int group = 0;
				for(const std::size_t place : {at, at + 1, at + 2}) group = group << 8 | static_cast<unsigned char>(line[place]);
				for(const int shift : {18, 12, 6, 0}) encoded += sixBitCharacter(group >> shift & 63);
			}
			encoded += "\n";
		}
		return encoded + "`\nend";
	}
}

textCodecs codecsOf::mail() {
	return {
		{"qp", isQuotedPrintable, quotedPrintableBytes, quotedPrintableOf, true},
		{"mime", [](const std::string& text) { return regex::matches(ENCODED_WORD, text); }, headerText, encodedWords,
			true},
		{"uuencode", [](const std::string& text) { return regex::matches(UUENCODED, text); }, uudecoded, uuencoded},
	};
}
