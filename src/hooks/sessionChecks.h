#pragma once
#include "hookMemory.h"

#include <string>

// What the hooks that run a project's tests know of a session: how often its turn was held because they fail, and
// whether the tests can speak for what it edited.
class sessionChecks {
public:
	explicit sessionChecks(const std::string& session);

	// Whether the tests failed when a turn last ended.
	bool isFailing() const;
	long long holds() const;
	// Fails when the count cannot be kept: a turn held then would be held for ever.
	void countHold() const;
	// The tests passed. Fails when that cannot be kept.
	void clearHolds() const;

	// Remembers an edit in the folder of the tests, or one elsewhere, which they say nothing about; whether it could.
	[[nodiscard]] bool noteEdit(bool isInside) const;
	// Whether it has edited files and none of them in that folder.
	bool onlyEditedOutside() const;

private:
	hookMemory memory;
};
