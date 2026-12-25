#pragma once
#include "lineBlock.h"
#include "tagScanner.h"

#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// The elements several lines of a markup open, followed to their closing tags as one scanner reads on. An element ends
// as it would if the markup began with it: a closing tag of what stands around it does not count.
class openElements : public tagScanner::listener {
public:
	// found holds a block for each element, whose first line is set and whose last line is set where the element ends.
	openElements(const tagNames& names, std::vector<lineBlock>& found) : names(&names), found(&found) {}

	// The element at a place of found starts there, in the line read next.
	void await(std::size_t place, tagScanner::place start) { awaited = expected{place, start}; }
	// Whether the scanner, which has read that line, met its tag; a tag it is still in is taken up.
	bool hasMet(const tagScanner& scanner);
	// Lets go of the elements whose end is not looked for as far as a line.
	void forgetBefore(std::size_t line);
	void join(openElements&& other);
	bool isEmpty() const { return nestings.empty() && unfinished.empty(); }

	void opened(tagScanner::piece element) override;
	void closed(const std::string& name, tagScanner::place start, tagScanner::place end) override;
	void passed(const tagScanner::piece& whole) override;

private:
	struct expected {
		std::size_t place;
		tagScanner::place start;
	};

	struct element {
		std::string name;
		// Those of found that this one stands for.
		std::vector<std::size_t> places;
	};

	// Elements open inside each other, the outermost, one of found, first.
	struct nesting {
		std::deque<element> elements;
		std::unordered_map<std::string, std::size_t> counts;

		void open(element inner);
		element takeInnermost();
		bool holds(const std::string& name) const;
		bool isAlike(const nesting& other) const;
	};

	const tagNames* names;
	std::vector<lineBlock>* found;
	std::vector<nesting> nestings;
	std::optional<expected> awaited;
	// Those whose own tag is still being read.
	std::vector<std::size_t> unfinished;

	std::vector<std::size_t> placesOf(const tagScanner::piece& piece);
	bool isWithinReach(const std::string& name, std::size_t place, std::size_t line) const;
	void end(const element& ended, std::size_t line);
	// Ends the innermost element of a name, and gives those inside it, which the closing tag does not concern.
	nesting closeIn(nesting& around, const std::string& name, std::size_t line);
	void add(nesting&& more);
};
