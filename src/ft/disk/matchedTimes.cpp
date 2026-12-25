#include "matchedTimes.h"

#include "decodedFile.h"
#include "files.h"
#include "guardLimit.h"
#include "lineFilter.h"
#include "lineScan.h"
#include "numbers.h"
#include "regex.h"
#include "shownPath.h"
#include "wallClock.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <vector>

namespace {
	constexpr int MOST_LINES = 500;
	constexpr double MICROSECONDS = 1000000;
	const std::string CLOCK = "(\\d{2}):(\\d{2}):(\\d{2})(?:\\.(\\d+))?";
	const std::string ISO_STAMP = "~\\b(\\d{4})-(\\d{2})-(\\d{2})[T ]" + CLOCK
		+ "\\s?(Z|[+-]\\d{2}:?\\d{2})(?![\\w:])~";
	const std::string ACCESS_LOG_STAMP = "~\\b(\\d{2})/([A-Z][a-z]{2})/(\\d{4}):" + CLOCK + " ([+-]\\d{4})\\b~";
	const Strings MONTHS = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

	// The time a matching line carries, with its zone.
	struct lineTime {
		// The zone as written, and its seconds east of UTC.
		std::string zone;
		long long offset = 0;
		double utc = 0;
		// "a.log:39"
		std::string where;
		bool isWholeWord = false;
	};

	std::optional<long long> offsetOf(const std::string& zone) {
		if(zone == "Z") return 0;
		const std::string digits = text::replace(":", "", zone.substr(1));
		const long long minutes = text::toInteger(digits.substr(2));
		if(minutes > 59) return std::nullopt;
		const long long seconds = text::toInteger(digits.substr(0, 2)) * 3600 + minutes * 60;
		if(zone[0] == '-') return -seconds;
		return seconds;
	}

	// Groups 4 to 8 of both stamps are the hour, minute, second, fraction and zone. A day past its month's end
	// carries over into the next; any other number out of range is no time.
	std::optional<lineTime> reading(const regex::match& stamp, long long year, long long month, long long day) {
		const long long hour = text::toInteger(stamp[4]);
		const long long minute = text::toInteger(stamp[5]);
		const long long second = text::toInteger(stamp[6]);
		const std::optional<long long> offset = offsetOf(stamp[8]);
		const bool isDate = month >= 1 && month <= 12 && day >= 1 && day <= 31;
		if(!isDate || hour > 24 || minute > 59 || second > 60 || !offset) return std::nullopt;
		const long long days = wallClock::daysBefore(static_cast<int>(year), static_cast<int>(month), 1) + day - 1;
		const long long seconds = days * 86400 + hour * 3600 + minute * 60 + second - *offset;
		const long long fraction = text::toInteger(text::padRight(stamp[7].substr(0, 6), 6, '0'));
		lineTime time;
		time.zone = stamp[8];
		time.offset = *offset;
		time.utc = static_cast<double>(seconds) + static_cast<double>(fraction) / MICROSECONDS;
		return time;
	}

	// The first stamp with a zone on the line.
	std::optional<lineTime> timeOf(std::string_view line) {
		if(const auto iso = regex::first(ISO_STAMP, line)) {
			return reading(*iso, text::toInteger((*iso)[1]), text::toInteger((*iso)[2]), text::toInteger((*iso)[3]));
		}
		const auto logged = regex::first(ACCESS_LOG_STAMP, line);
		if(!logged) return std::nullopt;
		const auto month = std::find(MONTHS.begin(), MONTHS.end(), (*logged)[2]) - MONTHS.begin() + 1;
		return reading(*logged, text::toInteger((*logged)[3]), month, text::toInteger((*logged)[1]));
	}

	// Whether some match on the line stands on its own, with no letter, digit or _ right before or after it.
	bool matchesAWholeWord(std::string_view line, const Strings& patterns) {
		for(const std::string& pattern : patterns) {
			for(const regex::match& found : regex::all(pattern, line)) {
				const std::size_t start = static_cast<std::size_t>(found.offset());
				const bool followsWord = start > 0 && text::isWordByte(line[start - 1]);
				const bool precedesWord = found.end() < line.size() && text::isWordByte(line[found.end()]);
				if(!followsWord && !precedesWord) return true;
			}
		}
		return false;
	}

	// Each matching line the filter keeps that carries a time with its zone; none when there is too much to read again.
	std::vector<lineTime> timesOf(const Strings& paths, const Strings& patterns, const lineFilter& filter) {
		std::vector<lineTime> times;
		const lineMatcher matcher(patterns);
		int matching = 0;
		for(const std::string& path : paths) {
			if(files::size(path) > guardLimit::LARGEST_FILE) return {};
			const std::unique_ptr<byteStream> stream = decodedFile::open(path);
			if(!stream) continue;
			matcher.eachWhile(*stream, [&](long long number, std::string_view line) {
				if(!filter.keeps(line)) return true;
				matching++;
				std::optional<lineTime> time = timeOf(line);
				if(!time) return matching <= MOST_LINES;
				time->where = shownPath::of(path) + ":" + std::to_string(number);
				time->isWholeWord = matchesAWholeWord(line, patterns);
				times.push_back(*time);
				return matching <= MOST_LINES;
			});
			if(matching > MOST_LINES) return {};
		}
		return times;
	}

	std::size_t distinctOffsets(const std::vector<lineTime>& times) {
		std::vector<long long> offsets;
		for(const lineTime& time : times) offsets.push_back(time.offset);
		std::sort(offsets.begin(), offsets.end());
		return static_cast<std::size_t>(std::unique(offsets.begin(), offsets.end()) - offsets.begin());
	}

	std::string zonesOf(const std::vector<lineTime>& times) {
		Strings zones;
		for(const lineTime& time : times) {
			if(!text::isOneOf(time.zone, zones)) zones.push_back(time.zone);
		}
		return text::join(", ", zones);
	}

	std::string utcText(double seconds) {
		const long long microseconds = static_cast<long long>(numbers::rounded(seconds * MICROSECONDS));
		const long long whole = static_cast<long long>(std::floor(static_cast<double>(microseconds) / MICROSECONDS));
		const long long milliseconds = (microseconds - whole * static_cast<long long>(MICROSECONDS)) / 1000;
		return wallClock::format("Y-m-d H:i:s", whole, "UTC") + text::format(".%03lldZ", milliseconds);
	}
}

std::string matchedTimes::verdictWords(const Strings& paths, const Strings& patterns, const lineFilter& filter) {
	std::vector<lineTime> times = timesOf(paths, patterns, filter);
	std::string which = "matching lines";
	const auto isWhole = [](const lineTime& time) { return time.isWholeWord; };
	const auto whole = std::count_if(times.begin(), times.end(), isWhole);
	if(whole >= 2 && whole < std::ssize(times)) {
		std::erase_if(times, std::not_fn(isWhole));
		which = "whole-word matches";
	}
	const std::size_t zoneCount = distinctOffsets(times);
	if(zoneCount < 2) return "";
	const std::string zones = zonesOf(times);
	const auto isEarlier = [](const lineTime& left, const lineTime& right) { return left.utc < right.utc; };
	const auto [first, last] = std::minmax_element(times.begin(), times.end(), isEarlier);
	const long long apart = static_cast<long long>(numbers::rounded((last->utc - first->utc) * 1000));
	return "; the " + which + "' times are in " + std::to_string(zoneCount) + " zones ("
		+ zones + "): in UTC the earliest is " + first->where + " at " + utcText(first->utc) + " and the latest "
		+ last->where + " at " + utcText(last->utc) + ", " + std::to_string(apart) + " ms apart";
}
