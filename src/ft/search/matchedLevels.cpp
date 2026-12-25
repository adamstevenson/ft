#include "matchedLevels.h"

#include "logLevels.h"

void matchedLevels::add(std::string_view line) {
	if(!isCounting) return;
	lineCount++;
	isCounting = lineCount <= MOST_LINES && logLevels::isStampedEntry(line);
	if(isCounting) levels.add(line, 0);
}

std::string matchedLevels::words() const {
	if(!isCounting || !levels.isMixed()) return "";
	return "by level: " + levels.countsText();
}
