#include "wording.h"

#include "fail.h"
#include "ftReport.h"
#include "numbers.h"
#include "regex.h"
#include "shownPath.h"
#include "wallClock.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
	constexpr double KILO = 1024;
	constexpr double MEGA = KILO * 1024;
	constexpr double GIGA = MEGA * 1024;
	constexpr double TERA = GIGA * 1024;
	const std::string MIDDLE_CUT = " … ";

	// "timeout was lowered from 900 to 600, the most it takes"
	void sayLowered(const std::string& flag, const std::string& value, const std::string& most) {
		ftReport::reading(text::trimLeft(flag, "-") + " was lowered from " + value + " to " + most + ", the most it takes");
	}

	std::string scaled(long long bytes, double unit, const std::string& name) {
		return numbers::roundedText(static_cast<double>(bytes) / unit, 1) + name;
	}

	// From a megabyte up, the exact count gets its rounded scale beside it: seven digits take counting.
	std::string withRounded(long long bytes, const std::string& open, const std::string& close) {
		const std::string exact = quantity::of(bytes, "byte", "bytes");
		const double size = static_cast<double>(bytes);
		if(size < MEGA) return exact;
		if(size < GIGA) return exact + open + scaled(bytes, MEGA, "MB") + close;
		if(size < TERA) return exact + open + scaled(bytes, GIGA, "GB") + close;
		return exact + open + scaled(bytes, TERA, "TB") + close;
	}

	// c is find's suffix for bytes, as in find -size +4095c.
	double unitOf(const std::string& letter) {
		if(letter == "K") return KILO;
		if(letter == "M") return MEGA;
		if(letter == "G") return GIGA;
		if(letter == "T") return TERA;
		return 1;
	}
}

std::string quantity::readable(long long count, const std::string& singular, const std::string& plural) {
	if(count == 1) return "1 " + singular;
	return numbers::grouped(count) + " " + plural;
}

std::string briefList::of(const Strings& texts, std::size_t most) {
	if(texts.size() <= most) return text::join(", ", texts);
	const Strings shown(texts.begin(), texts.begin() + static_cast<std::ptrdiff_t>(most));
	return text::join(", ", shown) + " and " + std::to_string(texts.size() - most) + " more";
}

std::string briefList::ofPaths(const Strings& paths) {
	Strings shown;
	for(const std::string& path : paths) shown.push_back(shownPath::of(path));
	return of(shown);
}

std::string briefList::joined(const Strings& words) {
	if(words.empty()) return "";
	if(words.size() == 1) return words[0];
	return text::join(", ", Strings(words.begin(), words.end() - 1)) + " and " + words.back();
}

std::string duration::measured(double seconds) {
	return text::format("%.1fs", seconds);
}

long long duration::millisecondsSince(double started) {
	return static_cast<long long>(numbers::rounded((wallClock::preciseNow() - started) * 1000));
}

std::string duration::age(long long seconds) {
	seconds = std::max(0LL, seconds);
	if(seconds < 60) return std::to_string(seconds) + "s";
	if(seconds < 3600) return text::format("%lldm%02llds", seconds / 60, seconds % 60);
	if(seconds < 86400) return text::format("%lldh%02lldm", seconds / 3600, seconds % 3600 / 60);
	return text::format("%lldd%02lldh", seconds / 86400, seconds % 86400 / 3600);
}

std::string duration::ago(long long moment) {
	// Clocks of two machines, as those of a network drive, differ by so much without one of them being wrong.
	constexpr long long CLOCK_DIFFERENCE_SECONDS = 2;
	const long long passed = wallClock::now() - moment;
	if(passed < -CLOCK_DIFFERENCE_SECONDS) return "in the future, by " + age(-passed);
	return age(passed) + " ago";
}

std::string byteSize::label(long long bytes) {
	const double size = static_cast<double>(bytes);
	if(size < KILO * 2) return std::to_string(bytes) + "B";
	if(size < MEGA * 2) return numbers::roundedText(size / KILO, 0) + "KB";
	if(size < GIGA * 2) return scaled(bytes, MEGA, "MB");
	if(size < TERA * 2) return scaled(bytes, GIGA, "GB");
	return scaled(bytes, TERA, "TB");
}

std::string byteSize::exact(long long bytes) {
	return withRounded(bytes, " (", ")");
}

std::string byteSize::exactWithin(long long bytes) {
	return withRounded(bytes, ", ", "");
}

long long byteSize::parse(const std::string& text, const std::string& flag) {
	const std::optional<regex::match> found = regex::first("~^(\\d+(?:\\.\\d+)?)\\s*([kmgtbc]?)(?:i?b)?$~i",
		text::trim(text));
	if(!found) fail(flag + " takes a size like 500M, 10k, 2G or 4096c, not '" + text + "'");
	const double bytes = numbers::rounded(text::toReal((*found)[1]) * unitOf(text::upper((*found)[2])));
	constexpr long long MOST = std::numeric_limits<long long>::max();
	if(bytes >= static_cast<double>(MOST)) return MOST;
	return static_cast<long long>(bytes);
}

std::string byteSize::spelled(const std::string& text) {
	return text::upper(regex::replace("~(?:c|i?b)$~i", "", text::trim(text))) + "B";
}

std::string utf8Text::clipped(std::string_view text, std::size_t width) {
	if(width == 0 || text.size() <= width) return std::string(text);
	return std::string(text.substr(0, charStart(text, width))) + "…";
}

std::string utf8Text::middleClipped(std::string_view text, std::size_t width) {
	if(width == 0 || text.size() <= width) return std::string(text);
	const std::size_t kept = std::max(width, MIDDLE_CUT.size() + 2) - MIDDLE_CUT.size();
	const std::string head(text.substr(0, charStart(text, kept / 2)));
	return head + MIDDLE_CUT + std::string(text.substr(charStart(text, text.size() - (kept - kept / 2))));
}

std::size_t utf8Text::charStart(std::string_view text, std::size_t offset) {
	while(offset > 0 && offset < text.size() && (static_cast<unsigned char>(text[offset]) & 0xC0) == 0x80) offset--;
	return offset;
}

Strings textLines::of(std::string_view text) {
	const std::string lines = text::trimRight(text, "\n");
	if(lines.empty()) return {};
	return text::split("\n", lines);
}

Strings textLines::filled(Strings lines) {
	std::erase_if(lines, [](const std::string& line) { return text::trim(line).empty(); });
	return lines;
}

long long textLines::breaksIn(std::string_view text) {
	return std::count(text.begin(), text.end(), '\n');
}

long long textLines::countIn(std::string_view text) {
	const long long breaks = breaksIn(text);
	if(text.empty() || text.back() == '\n') return breaks;
	return breaks + 1;
}

long long wholeNumber::of(const std::string& value, const std::string& flag) {
	// 2 to the 63rd, the first number that is too large.
	constexpr double TOO_LARGE = 9223372036854775808.0;
	const double number = text::toReal(value);
	if(!text::isNumeric(value) || std::trunc(number) != number) {
		fail(flag + " takes a whole number, not '" + value + "'");
	}
	if(number >= TOO_LARGE) return std::numeric_limits<long long>::max();
	if(number <= -TOO_LARGE) return std::numeric_limits<long long>::min();
	return text::toInteger(value);
}

long long positiveNumber::loweredTo(const std::string& value, const std::string& flag, long long most) {
	if(!text::isDigits(value) || text::toReal(value) <= static_cast<double>(most)) return from(value, flag, most);
	sayLowered(flag, value, std::to_string(most));
	return most;
}

double givenSeconds::from(const std::string& value, const std::string& flag, double least, double most) {
	const double seconds = text::toReal(value);
	if(!text::isNumeric(value) || seconds < least) {
		fail(flag + " takes " + numbers::shown(least) + " to " + numbers::shown(most) + " seconds, not " + value);
	}
	if(seconds <= most) return seconds;
	sayLowered(flag, value, numbers::shown(most));
	return most;
}

long long positiveNumber::from(const std::string& value, const std::string& flag, long long most) {
	const long long number = text::toInteger(value);
	const bool isValid = text::isDigits(value) && number >= 1 && number <= most;
	if(!isValid) fail(flag + " takes a number from 1 to " + std::to_string(most) + ", not '" + value + "'");
	return number;
}
