#include "braceSpacing.h"

namespace {
	// Fewer uses than this are no style yet.
	const fileHabit TIGHT("){", 5);
	const fileHabit SPACED(") {", 5);
}

std::optional<habitBreak> braceSpacing::in(const std::string& written, const std::string& file) {
	if(const std::optional<habitBreak> found = TIGHT.brokenBy(") {", file, written)) return found;
	return SPACED.brokenBy("){", file, written);
}
