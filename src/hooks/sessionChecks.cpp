#include "sessionChecks.h"

#include "fail.h"
#include "files.h"

namespace {
	const std::string HOLDS = "holds";
	const std::string SCOPE = "scope";
	const std::string INSIDE = "inside";
	const std::string OUTSIDE = "outside";
}

sessionChecks::sessionChecks(const std::string& session) : memory(hookMemory::temporary("leanft-checks", session)) {}

bool sessionChecks::isFailing() const {
	return holds() > 0;
}

long long sessionChecks::holds() const {
	return memory.load()[HOLDS].integer();
}

void sessionChecks::countHold() const {
	if(memory.change([](Json& state) { state[HOLDS] = state[HOLDS].integer() + 1; })) return;
	fail("the turn is let go, as its holds cannot be counted: " + files::lastProblem());
}

void sessionChecks::clearHolds() const {
	if(!isFailing() || memory.change([](Json& state) { state[HOLDS] = 0; })) return;
	fail("the count of the holds cannot be cleared: " + files::lastProblem());
}

// One edit inside is enough for the tests to speak for the session.
bool sessionChecks::noteEdit(bool isInside) const {
	const std::string known = memory.load()[SCOPE].text();
	if(known == INSIDE || (known == OUTSIDE && !isInside)) return true;
	return memory.change([&](Json& state) {
		if(isInside) {
			state[SCOPE] = INSIDE;
		} else if(state[SCOPE].isNull()) {
			state[SCOPE] = OUTSIDE;
		}
	});
}

bool sessionChecks::onlyEditedOutside() const {
	return memory.load()[SCOPE].text() == OUTSIDE;
}
