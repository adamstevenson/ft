#pragma once
#include "tagScanner.h"

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Reads the lines of a markup in order and shows a visitor each element as it ends, and each comment, <?...?> and
// <!...>. An element that is never closed is not shown.
class tagReader : private tagScanner::listener {
public:
	using piece = tagScanner::piece;
	using visitor = std::function<void(const piece& ended)>;

	// The names must outlive it.
	tagReader(const tagNames& names, visitor visit) : scanner(names), visit(std::move(visit)) {}

	void readLine(std::string_view line) { scanner.readLine(line, *this); }
	bool isInElement() const { return !open.empty(); }

private:
	tagScanner scanner;
	visitor visit;
	// The elements open around the place being read, the innermost last, and how many of each name.
	std::vector<piece> open;
	std::unordered_map<std::string, std::size_t> openCounts;

	void opened(piece element) override;
	void closed(const std::string& name, tagScanner::place start, tagScanner::place end) override;
	void passed(const piece& whole) override { visit(whole); }
};
