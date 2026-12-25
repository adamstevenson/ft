#pragma once
#include "argParser.h"
#include "json.h"
#include "lineCondition.h"

#include <optional>
#include <string>
#include <string_view>

// The where and where_not line filters tally, stats and grep share: a line counts only when it also matches where
// and does not match where_not, a grep before the count in the same call. Each is a PCRE, or access-log field
// conditions (accessLogConditions).
class lineFilter {
public:
	static constexpr const char* USAGE = "[--where <re>] [--where-not <re>]";
	// A command's 'where' or 'where_not' parameter.
	static Json param(const std::string& name);

	// The modifiers are the command's own (i for ignore case), so where folds case as its pattern does.
	lineFilter(const flagValues& flags, const std::string& modifiers);

	enum class verdict {
		KEPT, LEFT_OUT,
		// PCRE gave up on the line, which is then not kept: the answer says how many there were (patternLimit).
		UNCHECKED
	};

	bool filters() const { return where || whereNot; }
	// Whether where or where_not is written as access-log fields, which only a single line has.
	bool readsLogFields() const;
	verdict judged(std::string_view line) const;
	bool keeps(std::string_view line) const { return judged(line) == verdict::KEPT; }
	// "40 lines", or "12 of 40 lines (where /5\d\d/)" when a filter narrowed them; line names one line.
	std::string linesWords(long long keptCount, long long readCount, const std::string& line) const;
	// " (where /5\d\d/, where not /GET/)" after a count, '' with no filter.
	std::string words() const;

private:
	std::optional<lineCondition> where;
	std::optional<lineCondition> whereNot;
};
