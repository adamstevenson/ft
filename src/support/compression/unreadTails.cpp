#include "unreadTails.h"

#include <algorithm>
#include <mutex>
#include <utility>

namespace {
	std::mutex guard;
	std::vector<unreadTails::tail> tails;
}

void unreadTails::add(const tail& found) {
	const std::lock_guard<std::mutex> lock(guard);
	if(std::find(tails.begin(), tails.end(), found) == tails.end()) tails.push_back(found);
}

std::vector<unreadTails::tail> unreadTails::taken() {
	const std::lock_guard<std::mutex> lock(guard);
	return std::exchange(tails, {});
}
