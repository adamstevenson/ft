#include "lineBreaks.h"

#include "text.h"

lineBreaks lineBreaks::in(std::string_view text) {
	lineBreaks breaks;
	if(!text.empty()) breaks.add(text);
	return breaks;
}

void lineBreaks::add(std::string_view piece) {
	const long long returns = text::countOf(piece, "\r");
	if(last == '\r' && piece.front() == '\n') pairs++;
	if(returns > 0) pairs += text::countOf(piece, "\r\n");
	carriageReturns += returns;
	lineFeeds += text::countOf(piece, "\n");
	last = piece.back();
}

std::string lineBreaks::described() const {
	const std::pair<long long, std::string> kinds[] = {{lf(), "LF"}, {crlf(), "CRLF"}, {cr(), "CR"}};
	Strings used;
	Strings counts;
	for(const auto& [count, kind] : kinds) {
		if(count == 0) continue;
		used.push_back(kind);
		counts.push_back(std::to_string(count) + " " + kind);
	}
	if(used.empty()) return "no line breaks";
	if(used.size() == 1) return used[0] + " line endings";
	return "mixed line endings (" + text::join(", ", counts) + ")";
}
