#include "punycode.h"

#include "encoding.h"
#include "regex.h"
#include "text.h"

#include <cstdint>

namespace {
	const std::string ENCODED_LABEL = "~(?<![A-Za-z0-9-])xn--([A-Za-z0-9-]+)~i";
	// A part of a name, as the group, or what is no part of one: the user before an @, looked for only where a host may
	// start, the :// behind a scheme, and a path, a query or a fragment.
	const std::string LABEL = "~(?<![^\\s/])[^\\s/?#@]++@|://|[?#]\\S*+|(?<!/)/(?!/)\\S*+|(?<=[^\\s/])/\\S*+"
		"|([^\\s./:@\\\\?#]++)~";
	// The other characters that IDNA takes for the dot between two parts.
	const Strings OTHER_DOTS = {"\u3002", "\uff0e", "\uff61"};
	const std::string CAPITAL = "~[\\p{Lu}\\p{Lt}]~u";
	// The most bytes DNS has for a label.
	constexpr std::size_t LONGEST_LABEL = 63;
	constexpr const char* PREFIX = "xn--";
	constexpr char DELIMITER = '-';

	// The constants of RFC 3492 for domain names.
	constexpr std::uint64_t BASE = 36;
	constexpr std::uint64_t LEAST_THRESHOLD = 1;
	constexpr std::uint64_t MOST_THRESHOLD = 26;
	constexpr std::uint64_t SKEW = 38;
	constexpr std::uint64_t DAMP = 700;
	constexpr std::uint64_t FIRST_BIAS = 72;
	constexpr std::uint64_t FIRST_CODE = 128;
	constexpr std::uint64_t HIGHEST_CODE = 0x10FFFF;
	constexpr std::uint64_t HIGHEST_DELTA = UINT32_MAX;
	constexpr std::string_view DIGITS = "abcdefghijklmnopqrstuvwxyz0123456789";

	std::uint64_t adapted(std::uint64_t delta, std::uint64_t points, bool isFirst) {
		if(isFirst) {
			delta /= DAMP;
		} else {
			delta /= 2;
		}
		delta += delta / points;
		std::uint64_t position = 0;
		while(delta > (BASE - LEAST_THRESHOLD) * MOST_THRESHOLD / 2) {
			delta /= BASE - LEAST_THRESHOLD;
			position += BASE;
		}
		return position + (BASE - LEAST_THRESHOLD + 1) * delta / (delta + SKEW);
	}

	std::uint64_t thresholdAt(std::uint64_t position, std::uint64_t bias) {
		if(position <= bias + LEAST_THRESHOLD) return LEAST_THRESHOLD;
		if(position >= bias + MOST_THRESHOLD) return MOST_THRESHOLD;
		return position - bias;
	}

	// The number that starts the text, which it is taken off; nothing for one that is cut or too large.
	std::optional<std::uint64_t> takeNumber(std::string_view& text, std::uint64_t bias) {
		std::uint64_t number = 0;
		std::uint64_t weight = 1;
		for(std::uint64_t position = BASE; ; position += BASE) {
			if(text.empty()) return std::nullopt;
			const std::size_t digit = DIGITS.find(text[0]);
			text.remove_prefix(1);
			if(digit == text::npos) return std::nullopt;
			number += digit * weight;
			if(number > HIGHEST_DELTA) return std::nullopt;
			const std::uint64_t threshold = thresholdAt(position, bias);
			if(digit < threshold) return number;
			weight *= BASE - threshold;
			if(weight > HIGHEST_DELTA) return std::nullopt;
		}
	}

	std::string numberText(std::uint64_t number, std::uint64_t bias) {
		std::string text;
		for(std::uint64_t position = BASE; ; position += BASE) {
			const std::uint64_t threshold = thresholdAt(position, bias);
			if(number < threshold) return text + DIGITS[number];
			text += DIGITS[threshold + (number - threshold) % (BASE - threshold)];
			number = (number - threshold) / (BASE - threshold);
		}
	}

	std::string utf8Of(const std::u32string& characters) {
		std::string text;
		for(const char32_t character : characters) text += encoding::characterFor(character);
		return text;
	}

	// The label without its xn--.
	std::optional<std::string> labelOf(const std::string& encoded) {
		const std::string lower = text::lower(encoded);
		const std::size_t plainEnd = lower.rfind(DELIMITER);
		std::u32string characters;
		std::string_view rest = lower;
		if(plainEnd != text::npos) {
			characters.assign(lower.begin(), lower.begin() + static_cast<std::ptrdiff_t>(plainEnd));
			rest.remove_prefix(plainEnd + 1);
		}
		std::uint64_t code = FIRST_CODE;
		std::uint64_t place = 0;
		std::uint64_t bias = FIRST_BIAS;
		while(!rest.empty()) {
			const std::optional<std::uint64_t> delta = takeNumber(rest, bias);
			if(!delta) return std::nullopt;
			const std::uint64_t points = characters.size() + 1;
			// Only the first one is counted from the start: each leaves the place after it.
			bias = adapted(*delta, points, place == 0);
			place += *delta;
			code += place / points;
			place %= points;
			if(code > HIGHEST_CODE) return std::nullopt;
			characters.insert(place, 1, static_cast<char32_t>(code));
			place++;
		}
		return utf8Of(characters);
	}

	std::u32string charactersOf(const std::string& text) {
		std::u32string characters;
		for(std::size_t at = 0; at < text.size(); at += encoding::characterLength(text, at)) {
			characters += encoding::codePointAt(text, at);
		}
		return characters;
	}

	// Nothing for a label no name can have.
	std::optional<std::string> encodedLabel(const std::string& given) {
		if(encoding::isAscii(given)) return given;
		const std::string label = text::lower(given);
		if(regex::matches(CAPITAL, label)) return std::nullopt;
		const std::u32string characters = charactersOf(label);
		// Each takes a byte or more.
		if(characters.size() > LONGEST_LABEL) return std::nullopt;
		std::string encoded;
		for(const char32_t character : characters) {
			if(character < FIRST_CODE) encoded += static_cast<char>(character);
		}
		std::uint64_t written = encoded.size();
		const std::uint64_t plain = written;
		if(plain > 0) encoded += DELIMITER;
		std::uint64_t code = FIRST_CODE;
		std::uint64_t delta = 0;
		std::uint64_t bias = FIRST_BIAS;
		while(written < characters.size()) {
			std::uint64_t next = HIGHEST_CODE;
			for(const char32_t character : characters) {
				if(character >= code && character < next) next = character;
			}
			delta += (next - code) * (written + 1);
			code = next;
			for(const char32_t character : characters) {
				if(character < code) delta++;
				if(character != code) continue;
				encoded += numberText(delta, bias);
				bias = adapted(delta, written + 1, written == plain);
				delta = 0;
				written++;
			}
			delta++;
			code++;
		}
		encoded = PREFIX + encoded;
		if(encoded.size() > LONGEST_LABEL) return std::nullopt;
		return encoded;
	}

	// Labels that only other dots stand between.
	std::optional<std::string> encodedLabels(std::string labels) {
		for(const std::string& dot : OTHER_DOTS) labels = text::replace(dot, ".", labels);
		Strings written;
		for(const std::string& label : text::split(".", labels)) {
			const std::optional<std::string> encoded = encodedLabel(label);
			if(!encoded) return std::nullopt;
			written.push_back(*encoded);
		}
		return text::join(".", written);
	}
}

bool punycode::isIn(const std::string& text) {
	return regex::matches(ENCODED_LABEL, text);
}

std::optional<std::string> punycode::decoded(const std::string& text) {
	bool isValid = isIn(text);
	const std::string decoded = regex::replaceEach(ENCODED_LABEL, [&isValid](const regex::match& label) {
		const std::optional<std::string> characters = labelOf(label[1]);
		if(!characters) isValid = false;
		return characters.value_or("");
	}, text);
	if(!isValid) return std::nullopt;
	return decoded;
}

std::optional<std::string> punycode::encoded(const std::string& text) {
	if(!encoding::isUtf8(text)) return std::nullopt;
	bool isValid = true;
	const std::string encoded = regex::replaceEach(LABEL, [&isValid](const regex::match& label) {
		if(!label.has(1)) return label[0];
		const std::optional<std::string> written = encodedLabels(label[1]);
		if(!written) isValid = false;
		return written.value_or("");
	}, text);
	if(!isValid) return std::nullopt;
	return encoded;
}
