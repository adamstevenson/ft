#include "lineFilter.h"

#include "wording.h"

Json lineFilter::param(const std::string& name) {
	if(name == "where") {
		return Json::object({{"type", "string"}, {"cli", "--where"}, {"placeholder", "re"},
			{"description", "PCRE or log fields: status>=500"}});
	}
	return Json::object({{"type", "string"}, {"cli", "--where-not"}, {"placeholder", "re"}, {"terse", true},
		{"description", "Lines must not match this PCRE, or these access-log fields"}});
}

lineFilter::lineFilter(const flagValues& flags, const std::string& modifiers) {
	if(flags.has("--where")) where.emplace(flags.text("--where"), modifiers);
	if(flags.has("--where-not")) whereNot.emplace(flags.text("--where-not"), modifiers);
}

bool lineFilter::readsLogFields() const {
	return (where && where->readsLogFields()) || (whereNot && whereNot->readsLogFields());
}

lineFilter::verdict lineFilter::judged(std::string_view line) const {
	if(where) {
		const std::optional<bool> isWanted = where->holds(line);
		if(!isWanted) return verdict::UNCHECKED;
		if(!*isWanted) return verdict::LEFT_OUT;
	}
	if(!whereNot) return verdict::KEPT;
	const std::optional<bool> isUnwanted = whereNot->holds(line);
	if(!isUnwanted) return verdict::UNCHECKED;
	if(*isUnwanted) return verdict::LEFT_OUT;
	return verdict::KEPT;
}

std::string lineFilter::linesWords(long long keptCount, long long readCount, const std::string& line) const {
	const std::string read = quantity::of(readCount, line, line + "s");
	if(!filters()) return read;
	return std::to_string(keptCount) + " of " + read + words();
}

std::string lineFilter::words() const {
	if(!filters()) return "";
	Strings named;
	if(where) named.push_back("where " + where->shown());
	if(whereNot) named.push_back("where not " + whereNot->shown());
	return " (" + text::join(", ", named) + ")";
}
