#pragma once
#include "accessLogConditions.h"

#include <optional>
#include <string>
#include <string_view>

// One where or where_not text. Written as access-log fields (accessLogConditions) it tests the fields of each
// access-log line; any other line, and any other text, is matched with the text as a PCRE.
class lineCondition {
public:
	lineCondition(const std::string& text, const std::string& modifiers);

	// Nothing when PCRE gave up on the line.
	std::optional<bool> holds(std::string_view line) const;
	bool readsLogFields() const { return conditions.given(); }
	// "/5\d\d/" for a PCRE, "status>=500" for field conditions: the text as a verdict names it. A PCRE that starts as a
	// condition on a log field is said to be one.
	const std::string& shown() const { return shownText; }

private:
	accessLogConditions conditions;
	// The PCRE the text reads as; '' for field conditions that do not compile as one, which match no line.
	std::string pattern;
	std::string shownText;
};
