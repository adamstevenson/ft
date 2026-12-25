#pragma once
#include <iterator>
#include <list>
#include <utility>

// Several readings of one text, begun at different lines. Those that have come to stand alike would read the rest of it
// alike, so they go on as one, and the work does not grow with their number.
namespace alikeReadings {
	template<typename reading>
	void join(std::list<reading>& readings) {
		for(auto first = readings.begin(); first != readings.end(); ++first) {
			auto other = std::next(first);
			while(other != readings.end()) {
				if(!first->isAlike(*other)) {
					++other;
					continue;
				}
				first->join(std::move(*other));
				other = readings.erase(other);
			}
		}
	}
}
