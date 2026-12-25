#include "openElements.h"

#include <algorithm>
#include <utility>

namespace {
	// How far the end of an element that may have none is looked for: a page can hold thousands of them.
	constexpr std::size_t UNCLOSED_LINES = 100;
}

void openElements::nesting::open(element inner) {
	counts[inner.name]++;
	elements.push_back(std::move(inner));
}

openElements::element openElements::nesting::takeInnermost() {
	element innermost = std::move(elements.back());
	elements.pop_back();
	counts[innermost.name]--;
	return innermost;
}

bool openElements::nesting::holds(const std::string& name) const {
	const auto count = counts.find(name);
	return count != counts.end() && count->second > 0;
}

bool openElements::nesting::isAlike(const nesting& other) const {
	const auto haveOneName = [](const element& own, const element& theirs) { return own.name == theirs.name; };
	return std::equal(elements.begin(), elements.end(), other.elements.begin(), other.elements.end(), haveOneName);
}

bool openElements::hasMet(const tagScanner& scanner) {
	if(!awaited) return true;
	const bool isInItsTag = scanner.isInTagFrom(awaited->start);
	if(isInItsTag) unfinished.push_back(awaited->place);
	awaited.reset();
	return isInItsTag;
}

void openElements::opened(tagScanner::piece piece) {
	element inner{piece.name, placesOf(piece)};
	if(nestings.empty() && inner.places.empty()) return;
	if(nestings.empty()) nestings.emplace_back();
	for(nesting& each : nestings) {
		each.open(std::move(inner));
		// One nesting that holds the places is enough.
		inner = {piece.name, {}};
	}
}

void openElements::closed(const std::string& name, tagScanner::place, tagScanner::place end) {
	const auto holdsIt = [&](const nesting& each) { return each.holds(name); };
	if(std::none_of(nestings.begin(), nestings.end(), holdsIt)) return;
	std::vector<nesting> before;
	before.swap(nestings);
	for(nesting& each : before) {
		nesting inside;
		if(each.holds(name)) inside = closeIn(each, name, end.line);
		add(std::move(each));
		add(std::move(inside));
	}
}

void openElements::passed(const tagScanner::piece& whole) {
	end({whole.name, placesOf(whole)}, whole.end.line);
}

std::vector<std::size_t> openElements::placesOf(const tagScanner::piece& piece) {
	std::vector<std::size_t> places;
	places.swap(unfinished);
	if(awaited && awaited->start == piece.start) {
		places.push_back(awaited->place);
		awaited.reset();
	}
	return places;
}

bool openElements::isWithinReach(const std::string& name, std::size_t place, std::size_t line) const {
	return line < (*found)[place].first + UNCLOSED_LINES || !text::isOneOf(name, names->unclosed);
}

void openElements::end(const element& ended, std::size_t line) {
	for(const std::size_t place : ended.places) {
		if(isWithinReach(ended.name, place, line)) (*found)[place] = {(*found)[place].first, line, ""};
	}
}

openElements::nesting openElements::closeIn(nesting& around, const std::string& name, std::size_t line) {
	std::vector<element> inner;
	while(around.elements.back().name != name) inner.push_back(around.takeInnermost());
	end(around.takeInnermost(), line);
	nesting inside;
	for(auto each = inner.rbegin(); each != inner.rend(); ++each) {
		if(!inside.elements.empty() || !each->places.empty()) inside.open(std::move(*each));
	}
	return inside;
}

void openElements::add(nesting&& more) {
	if(more.elements.empty()) return;
	const auto known = std::find_if(nestings.begin(), nestings.end(),
		[&](const nesting& each) { return each.isAlike(more); });
	if(known == nestings.end()) {
		nestings.push_back(std::move(more));
		return;
	}
	auto own = known->elements.begin();
	for(const element& theirs : more.elements) {
		own->places.insert(own->places.end(), theirs.places.begin(), theirs.places.end());
		++own;
	}
}

void openElements::forgetBefore(std::size_t line) {
	if(names->unclosed.empty()) return;
	for(nesting& each : nestings) {
		while(!each.elements.empty()) {
			element& outermost = each.elements.front();
			std::erase_if(outermost.places,
				[&](std::size_t place) { return !isWithinReach(outermost.name, place, line); });
			if(!outermost.places.empty()) break;
			each.counts[outermost.name]--;
			each.elements.pop_front();
		}
	}
	std::erase_if(nestings, [](const nesting& each) { return each.elements.empty(); });
}

void openElements::join(openElements&& other) {
	for(nesting& each : other.nestings) add(std::move(each));
	unfinished.insert(unfinished.end(), other.unfinished.begin(), other.unfinished.end());
}
