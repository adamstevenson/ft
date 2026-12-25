#include "boundaryRule.h"

#include "fail.h"
#include "hash.h"

void boundaryRule::require(const std::string& boundary) {
	if(boundary.size() >= MINIMUM_LENGTH) return;
	fail("boundary '" + boundary + "' is too short — it must be at least " + std::to_string(MINIMUM_LENGTH)
		+ " characters so it cannot occur in the content.\n  try: " + suggest());
}

std::string boundaryRule::suggest() {
	return "@@ft-" + hash::randomHex(6) + "@@";
}
