#include "text.h"

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {
	bool isDigit(char character) {
		return character >= '0' && character <= '9';
	}

	bool isBlank(char character) {
		return character == ' ' || (character >= '\t' && character <= '\r');
	}

	// A whole number of so many digits is a double without rounding.
	constexpr std::size_t MOST_EXACT_DIGITS = 15;

	// The bytes of the decimal number text starts with, sign included; 0 for none.
	std::size_t numberLength(std::string_view text) {
		std::size_t at = 0;
		const std::size_t size = text.size();
		if(at < size && (text[at] == '-' || text[at] == '+')) at++;
		std::size_t digits = 0;
		while(at < size && isDigit(text[at])) {
			at++;
			digits++;
		}
		if(at < size && text[at] == '.') {
			std::size_t fraction = at + 1;
			while(fraction < size && isDigit(text[fraction])) fraction++;
			digits += fraction - at - 1;
			if(digits > 0) at = fraction;
		}
		if(digits == 0) return 0;
		if(at < size && (text[at] == 'e' || text[at] == 'E')) {
			std::size_t exponent = at + 1;
			if(exponent < size && (text[exponent] == '-' || text[exponent] == '+')) exponent++;
			const std::size_t firstDigit = exponent;
			while(exponent < size && isDigit(text[exponent])) exponent++;
			if(exponent > firstDigit) at = exponent;
		}
		return at;
	}

	int sign(double difference) {
		if(difference < 0) return -1;
		if(difference > 0) return 1;
		return 0;
	}

	struct commonRun {
		std::size_t left = 0;
		std::size_t right = 0;
		std::size_t length = 0;
	};

	// memmem passes over most of the text, where string_view::find() stops at every place the first byte stands.
	std::size_t placeOf(std::string_view part, std::string_view text, std::size_t from) {
		const void* found = ::memmem(text.data() + from, text.size() - from, part.data(), part.size());
		if(found == nullptr) return text::npos;
		return static_cast<std::size_t>(static_cast<const char*>(found) - text.data());
	}

	// The first of the longest ones: at each place of the left text only a run longer than the best so far is looked for.
	commonRun longestCommonRun(std::string_view left, std::string_view right) {
		commonRun best;
		for(std::size_t at = 0; at + best.length < left.size(); at++) {
			std::size_t place = placeOf(left.substr(at, best.length + 1), right, 0);
			while(place != text::npos) {
				const std::string_view here = left.substr(at);
				const std::string_view there = right.substr(place);
				const auto parting = std::mismatch(here.begin(), here.end(), there.begin(), there.end());
				best = {at, place, static_cast<std::size_t>(parting.first - here.begin())};
				if(best.length == here.size()) return best;
				place = placeOf(left.substr(at, best.length + 1), right, place + 1);
			}
		}
		return best;
	}

	// The longest common run, and the same again of the parts before it and of the parts after it.
	std::size_t commonBytes(std::string_view left, std::string_view right) {
		std::size_t common = 0;
		std::vector<std::pair<std::string_view, std::string_view>> parts = {{left, right}};
		while(!parts.empty()) {
			const auto [one, other] = parts.back();
			parts.pop_back();
			if(one.empty() || other.empty()) continue;
			const commonRun run = longestCommonRun(one, other);
			if(run.length == 0) continue;
			common += run.length;
			parts.emplace_back(one.substr(0, run.left), other.substr(0, run.right));
			parts.emplace_back(one.substr(run.left + run.length), other.substr(run.right + run.length));
		}
		return common;
	}

	std::string_view digitRun(std::string_view text, std::size_t at) {
		std::size_t end = at;
		while(end < text.size() && isDigit(text[end])) end++;
		return text.substr(at, end - at);
	}

	int compareDigitRuns(std::string_view left, std::string_view right) {
		while(left.size() > 1 && left[0] == '0') left.remove_prefix(1);
		while(right.size() > 1 && right[0] == '0') right.remove_prefix(1);
		if(left.size() != right.size()) return sign(static_cast<double>(left.size()) - static_cast<double>(right.size()));
		return left.compare(right);
	}
}

std::string text::trimLeft(std::string_view text, std::string_view characters) {
	const std::size_t first = text.find_first_not_of(characters);
	if(first == npos) return "";
	return std::string(text.substr(first));
}

std::string text::trimRight(std::string_view text, std::string_view characters) {
	const std::size_t last = text.find_last_not_of(characters);
	if(last == npos) return "";
	return std::string(text.substr(0, last + 1));
}

std::string text::trim(std::string_view text, std::string_view characters) {
	return std::string(trimmed(text, characters));
}

std::string_view text::trimmed(std::string_view text, std::string_view characters) {
	const std::size_t first = text.find_first_not_of(characters);
	if(first == npos) return {};
	const std::size_t last = text.find_last_not_of(characters);
	return text.substr(first, last - first + 1);
}

Strings text::split(std::string_view delimiter, std::string_view text, long long limit) {
	Strings pieces;
	std::size_t from = 0;
	while(limit <= 0 || static_cast<long long>(pieces.size()) + 1 < limit) {
		const std::size_t at = text.find(delimiter, from);
		if(at == npos) break;
		pieces.emplace_back(text.substr(from, at - from));
		from = at + delimiter.size();
	}
	pieces.emplace_back(text.substr(from));
	if(limit >= 0) return pieces;
	const long long kept = std::max(0LL, static_cast<long long>(pieces.size()) + limit);
	pieces.resize(static_cast<std::size_t>(kept));
	return pieces;
}

std::string text::join(std::string_view separator, const Strings& parts) {
	std::string joined;
	bool isFirst = true;
	for(const std::string& part : parts) {
		if(!isFirst) joined += separator;
		joined += part;
		isFirst = false;
	}
	return joined;
}

std::string text::replace(std::string_view search, std::string_view with, std::string_view subject, long long* count) {
	if(count != nullptr) *count = 0;
	if(search.empty()) return std::string(subject);
	std::string replaced;
	replaced.reserve(subject.size());
	std::size_t from = 0;
	while(true) {
		const std::size_t at = subject.find(search, from);
		if(at == npos) break;
		replaced += subject.substr(from, at - from);
		replaced += with;
		from = at + search.size();
		if(count != nullptr) (*count)++;
	}
	replaced += subject.substr(from);
	return replaced;
}

std::string text::repeat(std::string_view text, long long times) {
	std::string repeated;
	for(long long turn = 0; turn < times; turn++) repeated += text;
	return repeated;
}

long long text::countOf(std::string_view text, std::string_view needle) {
	if(needle.empty()) return 0;
	if(needle.size() == 1) return std::count(text.begin(), text.end(), needle[0]);
	long long count = 0;
	std::size_t at = text.find(needle);
	while(at != npos) {
		count++;
		at = text.find(needle, at + needle.size());
	}
	return count;
}

bool text::contains(std::string_view text, std::string_view needle) {
	return text.find(needle) != npos;
}

bool text::startsWith(std::string_view text, std::string_view prefix) {
	return text.substr(0, prefix.size()) == prefix;
}

bool text::endsWith(std::string_view text, std::string_view suffix) {
	return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

bool text::isOneOf(std::string_view text, const Strings& choices) {
	return std::find(choices.begin(), choices.end(), text) != choices.end();
}

std::string text::part(std::string_view text, long long start) {
	return part(text, start, std::numeric_limits<long long>::max());
}

std::string text::part(std::string_view text, long long start, long long length) {
	const long long size = static_cast<long long>(text.size());
	if(start < 0) start = std::max(0LL, size + start);
	if(start >= size) return "";
	long long end = size;
	if(length < 0) end = size + length;
	if(length >= 0 && length < size - start) end = start + length;
	if(end <= start) return "";
	return std::string(text.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start)));
}

std::string text::lower(std::string_view text) {
	std::string lowered(text);
	for(char& character : lowered) {
		if(character >= 'A' && character <= 'Z') character = static_cast<char>(character + 32);
	}
	return lowered;
}

std::string text::upper(std::string_view text) {
	std::string raised(text);
	for(char& character : raised) {
		if(character >= 'a' && character <= 'z') character = static_cast<char>(character - 32);
	}
	return raised;
}

std::string text::padLeft(std::string_view text, std::size_t width, char with) {
	std::string padded(text);
	if(padded.size() < width) padded.insert(0, width - padded.size(), with);
	return padded;
}

std::string text::padRight(std::string_view text, std::size_t width, char with) {
	std::string padded(text);
	if(padded.size() < width) padded.append(width - padded.size(), with);
	return padded;
}

std::string text::wrap(std::string_view text, std::size_t width) {
	std::string wrapped;
	const std::size_t size = text.size();
	std::size_t lineStart = 0;
	std::size_t lastSpace = 0;
	for(std::size_t at = 0; at < size; at++) {
		if(text[at] == '\n') {
			wrapped += text.substr(lineStart, at - lineStart + 1);
			lineStart = at + 1;
			lastSpace = lineStart;
			continue;
		}
		if(text[at] == ' ') {
			if(at - lineStart >= width) {
				wrapped += text.substr(lineStart, at - lineStart);
				wrapped += '\n';
				lineStart = at + 1;
			}
			lastSpace = at;
			continue;
		}
		if(at - lineStart >= width && lineStart >= lastSpace) {
			wrapped += text.substr(lineStart, at - lineStart);
			wrapped += '\n';
			lineStart = at;
			lastSpace = at;
			continue;
		}
		if(at - lineStart >= width && lineStart < lastSpace) {
			wrapped += text.substr(lineStart, lastSpace - lineStart);
			wrapped += '\n';
			lineStart = lastSpace + 1;
			lastSpace = lineStart;
		}
	}
	wrapped += text.substr(std::min(lineStart, size));
	return wrapped;
}

std::string text::format(const char* pattern, ...) {
	va_list measured;
	va_start(measured, pattern);
	va_list written;
	va_copy(written, measured);
	const int length = std::vsnprintf(nullptr, 0, pattern, measured);
	va_end(measured);
	std::string formatted(static_cast<std::size_t>(std::max(length, 0)), '\0');
	std::vsnprintf(formatted.data(), formatted.size() + 1, pattern, written);
	va_end(written);
	return formatted;
}

std::size_t text::leadingRun(std::string_view text, std::string_view characters) {
	const std::size_t end = text.find_first_not_of(characters);
	if(end == npos) return text.size();
	return end;
}

bool text::isDigits(std::string_view text) {
	return !text.empty() && std::all_of(text.begin(), text.end(), isDigit);
}

bool text::isHexDigits(std::string_view text) {
	return !text.empty() && text.find_first_not_of("0123456789abcdefABCDEF") == npos;
}

bool text::isNumeric(std::string_view text) {
	while(!text.empty() && isBlank(text.front())) text.remove_prefix(1);
	while(!text.empty() && isBlank(text.back())) text.remove_suffix(1);
	return !text.empty() && numberLength(text) == text.size();
}

double text::toReal(std::string_view text) {
	while(!text.empty() && isBlank(text.front())) text.remove_prefix(1);
	if(text.size() <= MOST_EXACT_DIGITS && std::all_of(text.begin(), text.end(), isDigit)) {
		long long whole = 0;
		for(const char digit : text) whole = whole * 10 + (digit - '0');
		return static_cast<double>(whole);
	}
	const std::string number(text.substr(0, numberLength(text)));
	if(number.empty()) return 0;
	return std::strtod(number.c_str(), nullptr);
}

long long text::toInteger(std::string_view text) {
	while(!text.empty() && isBlank(text.front())) text.remove_prefix(1);
	const std::string number(text.substr(0, numberLength(text)));
	if(number.empty()) return 0;
	if(number.find_first_of(".eE") == npos) return std::strtoll(number.c_str(), nullptr, 10);
	const double real = std::strtod(number.c_str(), nullptr);
	if(real >= 9.2233720368547758e18 || real <= -9.2233720368547758e18) return 0;
	return static_cast<long long>(real);
}

int text::compareValues(std::string_view left, std::string_view right) {
	const bool isLeftNumber = isNumeric(left);
	const bool isRightNumber = isNumeric(right);
	if(isLeftNumber && isRightNumber) return sign(toReal(left) - toReal(right));
	if(isLeftNumber) return -1;
	if(isRightNumber) return 1;
	return left.compare(right);
}

int text::compareNaturally(std::string_view left, std::string_view right) {
	std::size_t leftAt = 0;
	std::size_t rightAt = 0;
	while(leftAt < left.size() && rightAt < right.size()) {
		if(isDigit(left[leftAt]) && isDigit(right[rightAt])) {
			const std::string_view leftRun = digitRun(left, leftAt);
			const std::string_view rightRun = digitRun(right, rightAt);
			const int order = compareDigitRuns(leftRun, rightRun);
			if(order != 0) return order;
			leftAt += leftRun.size();
			rightAt += rightRun.size();
			continue;
		}
		const int order = static_cast<unsigned char>(left[leftAt]) - static_cast<unsigned char>(right[rightAt]);
		if(order != 0) return order;
		leftAt++;
		rightAt++;
	}
	return sign(static_cast<double>(left.size() - leftAt) - static_cast<double>(right.size() - rightAt));
}

double text::similarPercent(std::string_view left, std::string_view right) {
	if(left.empty() && right.empty()) return 0;
	return static_cast<double>(commonBytes(left, right)) * 2.0 * 100.0 / static_cast<double>(left.size() + right.size());
}

std::string text::shellQuoted(std::string_view argument) {
	return "'" + replace("'", "'\\''", argument) + "'";
}

std::string text::shellLine(const Strings& arguments) {
	Strings quoted;
	for(const std::string& argument : arguments) quoted.push_back(shellQuoted(argument));
	return join(" ", quoted);
}

std::string text::shellWord(std::string_view argument) {
	const auto isPlain = [](unsigned char byte) {
		return std::isalnum(byte) || std::string_view("/._-+:@%,").find(static_cast<char>(byte)) != npos;
	};
	if(!argument.empty() && std::all_of(argument.begin(), argument.end(), isPlain)) return std::string(argument);
	return shellQuoted(argument);
}
