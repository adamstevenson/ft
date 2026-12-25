#pragma once
#include "accessLogLine.h"
#include "text.h"

#include <string>
#include <vector>

// A where written as access-log fields instead of a PCRE: status>=500, status=5xx, path=/api/*, several joined by
// commas, && or "and" (or spaces alone), all of which must hold. A text reads so only when EVERY piece is
// <field><op><value>: a field accessLogLine names, then = (or ==) != >= <= > or <, then a value that fits the
// field. status, bytes and duration take a number with any operator, written as writtenNumber reads one, and status
// also a mask with x for a digit (5xx) with = or !=. A text field takes = or != and a value with no PCRE metacharacter
// save a trailing * (a prefix) and no second condition. A value may stand in quotes. Any other text is the PCRE it
// always was. A PCRE someone would write reads as fields only in a key=value log (status=500), whose lines are no
// access-log lines, and lineCondition matches those with the PCRE, so such a search finds what it always found.
class accessLogConditions {
public:
	// The conditions the text holds; none when a piece of it is no condition, and the text is then a PCRE.
	static accessLogConditions of(const std::string& text, bool foldsCase);
	// Why a text that starts as a condition on a log field is not read as one, '' for every other text: it matches no
	// line of an access log as a PCRE, which reads as an answer.
	static std::string problemIn(const std::string& text);

	bool given() const { return !conditions.empty(); }
	bool holdFor(const accessLogFields& fields) const;

private:
	struct condition {
		accessLogFields::place field;
		std::string op;
		// What the field is compared with when pattern is ''.
		double number = 0;
		std::string pattern;
	};
	std::vector<condition> conditions;

	static std::vector<condition> conditionsOf(const Strings& pieces, bool foldsCase);
	static bool readCondition(const std::string& piece, bool foldsCase, condition& read);
	static bool readNumeric(const std::string& value, condition& read);
	static bool readText(std::string value, bool foldsCase, condition& read);
	static bool holds(const accessLogFields& fields, const condition& condition);
};
