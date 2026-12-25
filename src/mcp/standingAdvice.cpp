#include "standingAdvice.h"

#include "ftResult.h"
#include "listingNotes.h"
#include "text.h"

namespace {
	bool isAdvice(const std::string& line) {
		return text::startsWith(line, ftResult::NOTE_PREFIX) && text::endsWith(line, sizeAgeChoice::NOTE_END);
	}
}

std::string standingAdvice::saidOnce(const std::string& reply) {
	if(!text::contains(reply, sizeAgeChoice::NOTE_END)) return reply;
	Strings kept;
	for(const std::string& line : text::split("\n", reply)) {
		const bool isAdviceLine = isAdvice(line);
		if(isAdviceLine && isGiven) continue;
		isGiven = isGiven || isAdviceLine;
		kept.push_back(line);
	}
	return text::join("\n", kept);
}
