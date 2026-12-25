#include "tagReader.h"

#include <utility>

void tagReader::opened(piece element) {
	openCounts[element.name]++;
	open.push_back(std::move(element));
}

void tagReader::closed(const std::string& name, tagScanner::place start, tagScanner::place end) {
	const auto count = openCounts.find(name);
	if(count == openCounts.end() || count->second == 0) return;
	// What was opened inside it and never closed ends with it.
	while(open.back().name != name) {
		openCounts[open.back().name]--;
		open.pop_back();
	}
	piece ended = std::move(open.back());
	open.pop_back();
	count->second--;
	ended.contentEnd = start;
	ended.end = end;
	visit(ended);
}
