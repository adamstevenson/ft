#include "lockPatience.h"

#include "wallClock.h"

namespace {
	constexpr double MOST_WAITED_SECONDS = 5;
}

bool lockPatience::waits(double seconds) {
	static double waited = 0;
	if(waited >= MOST_WAITED_SECONDS) return false;
	const double start = wallClock::preciseNow();
	wallClock::sleep(seconds);
	waited += wallClock::preciseNow() - start;
	return true;
}
