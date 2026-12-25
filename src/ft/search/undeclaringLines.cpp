#include "undeclaringLines.h"

undeclaringLines::undeclaringLines(const fileFormat& format) : hasFences(format.hasFences()) {
	const codeLexis* lexis = format.blocks().language();
	if(lexis == nullptr) return;
	reader.emplace(*lexis);
	// A file that begins with <? leaves the page at once. One without it, a part of a script, is read as a page, in which
	// no line is passed over.
	if(lexis->isInPages) reader->startInPage();
}

bool undeclaringLines::holds(std::string_view line) {
	if(hasFences) return fences.holds(line);
	if(!reader) return false;
	const bool isAway = reader->isAwayFromCode();
	reader->readLine(line.substr(0, line.find_last_not_of("\r\n") + 1), [](auto...) {});
	return isAway;
}
