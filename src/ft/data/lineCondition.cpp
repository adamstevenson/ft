#include "lineCondition.h"

#include "regex.h"
#include "regexTools.h"

lineCondition::lineCondition(const std::string& text, const std::string& modifiers)
	: conditions(accessLogConditions::of(text, text::contains(modifiers, "i"))) {
	if(!conditions.given()) {
		pattern = regexTools::delimit(text, modifiers);
		shownText = "/" + text + "/";
		if(!accessLogConditions::problemIn(text).empty()) shownText += ", matched as a PCRE";
		return;
	}
	if(regexTools::problem(text, modifiers).empty()) pattern = regexTools::delimit(text, modifiers);
	shownText = text::trim(text);
}

std::optional<bool> lineCondition::holds(std::string_view line) const {
	if(conditions.given()) {
		const accessLogFields* fields = accessLogLine::fieldsOf(line);
		if(fields != nullptr) return conditions.holdFor(*fields);
	}
	if(pattern.empty()) return false;
	const bool matches = regex::matches(pattern, line);
	if(regex::lastFailed()) return std::nullopt;
	return matches;
}
