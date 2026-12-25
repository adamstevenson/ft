#include "conditionalCode.h"

#include "lineBlock.h"

namespace {
	// None stands so deep. Past that many all readings of a text are alike again, and one goes on for all.
	constexpr std::size_t MOST_CONDITIONS = 15;
}

conditionalCode::directive conditionalCode::of(std::string_view line) {
	if(lineShape::isBlank(line)) return directive::BLANK;
	line.remove_prefix(lineShape::indentOf(line));
	if(!line.starts_with('#')) return directive::NONE;
	line.remove_prefix(1);
	if(lineShape::startsWithWord(line, "endif")) return directive::ENDIF;
	for(const std::string_view word : {"if", "ifdef", "ifndef"}) {
		if(lineShape::startsWithWord(line, word)) return directive::IF;
	}
	for(const std::string_view word : {"else", "elif", "elifdef", "elifndef", "elseif"}) {
		if(lineShape::startsWithWord(line, word)) return directive::ELSE;
	}
	return directive::NONE;
}

bool laterAlternatives::hold(std::string_view line) {
	using conditionalCode::directive;
	const directive met = conditionalCode::of(line);
	if(openConditions == 0) {
		if(met == directive::IF) isStillEmpty = true;
		if(met == directive::NONE || met == directive::ENDIF) isStillEmpty = false;
		if(met != directive::ELSE || isStillEmpty) return false;
		openConditions = 1;
		return true;
	}
	if(met == directive::IF && openConditions < MOST_CONDITIONS) openConditions++;
	if(met == directive::ENDIF) openConditions--;
	return true;
}
