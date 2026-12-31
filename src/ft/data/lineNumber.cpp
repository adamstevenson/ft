#include "lineNumber.h"

#include "regex.h"
#include "regexTools.h"
#include "text.h"

namespace {
	// 1.0E-5, but not the start of a hash such as 12e4567.
	const std::string WITH_EXPONENT = "(?<![\\w.])-?(?:\\d+(?:\\.\\d+)?|\\.\\d+)[eE][+-]?\\d{1,3}(?!\\w|\\.\\d)";
	// 2k, 1.5M: writtenNumber scales it.
	const std::string SUFFIXED = "(?<![\\w.])-?\\d+(?:\\.\\d+)?[kKM](?!\\w)";
	// 1,234,567.8, but not the start of a longer list such as 100,200,3 or [100,200].
	const std::string WITH_COMMAS = "(?<![\\w.,[])-?\\d{1,3}(?:,\\d{3})+(?:\\.\\d+)?(?![\\d,])";
	const std::string FROM_POINT = "(?<![\\w.])-?\\.\\d+";
	// The hyphen in shard-12 is no sign.
	const std::string PLAIN = "(?:(?<!\\w)-)?\\d+(?:\\.\\d+)?";
	constexpr std::string_view UNIT_STARTS = "kKMGTP";
	const std::string UNIT = "~^[kKMGTP](?:i?B)?(?!\\w)~";

	// The unit a text starts with, '' for none.
	std::string_view unitAt(std::string_view text) {
		if(text.empty() || !text::contains(UNIT_STARTS, text.substr(0, 1))) return {};
		std::vector<std::string_view> groups;
		if(!regex::find(UNIT, text, groups)) return {};
		return groups[0];
	}
}

lineNumber lineNumber::first(bool takesCommas) {
	std::string alternatives = WITH_EXPONENT + "|" + SUFFIXED;
	if(takesCommas) alternatives += "|" + WITH_COMMAS;
	return lineNumber("~" + alternatives + "|" + FROM_POINT + "|" + PLAIN + "~", takesCommas, true);
}

lineNumber lineNumber::matching(const std::string& pattern) {
	return lineNumber(pattern, false, false);
}

lineNumber::reading lineNumber::in(std::string_view line) const {
	if(readsWholeLines) {
		const std::string_view written = text::trimmed(line);
		const writtenNumber::reading number = writtenNumber::of(written);
		if(number.isNumber()) return {outcome::NUMBER, written, number};
	}
	std::string_view written;
	if(!regexTools::firstValue(delimited, line, written)) {
		if(regex::lastFailed()) return {outcome::UNCHECKED, {}, {}};
		return {};
	}
	written = text::trimmed(written);
	const writtenNumber::reading number = writtenNumber::of(written);
	if(!number.isNumber()) return {outcome::NOT_A_NUMBER, written, number};
	reading found = {outcome::NUMBER, written, number};
	const std::size_t end = static_cast<std::size_t>(written.data() - line.data()) + written.size();
	if(looksForUnits) found.unit = unitAt(line.substr(end));
	return found;
}
