#pragma once

class flagValues;

namespace emptyRule {
	// Refuses a --name without a glob or an empty --regex, as an unset shell variable leaves them. A search takes one
	// for no condition at all, and rm or mv by such a rule would take every file.
	void refuse(const flagValues& flags);
}
