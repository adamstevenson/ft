#include "unreadTails.h"

#include "process.h"

#include <algorithm>
#include <mutex>
#include <utility>

namespace {
	using tailsHeld = std::lock_guard<std::recursive_mutex>;

	// Guarded by process::sharedState().
	std::vector<unreadTails::tail> tails;
}

void unreadTails::add(const tail& found) {
	const tailsHeld held(process::sharedState());
	if(std::find(tails.begin(), tails.end(), found) == tails.end()) tails.push_back(found);
}

std::vector<unreadTails::tail> unreadTails::taken() {
	const tailsHeld held(process::sharedState());
	return std::exchange(tails, {});
}
