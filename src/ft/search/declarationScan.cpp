#include "declarationScan.h"

#include "regex.h"
#include "undeclaringLines.h"

namespace {
	// Only a function's parameter list is joined; an open array in a const is data, not a header.
	const std::string HEADER_START = "~\\b(?:function|def|fn|func|fun)\\b~";

	bool isClosed(std::string_view header) {
		return text::countOf(header, "(") <= text::countOf(header, ")");
	}

	bool opensHeader(const std::string& line) {
		return regex::matches(HEADER_START, line) && !isClosed(line);
	}

	// "function load(" and "$path," make "function load($path,"; then "$mode" makes "function load($path, $mode".
	std::string joined(const std::string& header, std::string_view line) {
		const std::string next = text::trim(line);
		if(text::endsWith(header, "(") || text::startsWith(next, ")")) return header + next;
		return header + " " + next;
	}
}

declarationScan declarationScan::of(byteStream& stream, const fileFormat& format) {
	const std::string pattern = format.outline();
	undeclaringLines undeclaring(format);
	declarationScan scan;
	// Those of the comment or text being read. They count after all when it never ends.
	orderedMap<long long, std::string> passedOver;
	// The line of the header still being joined, 0 for none.
	long long open = 0;
	std::string_view line;
	while(stream.nextLine(line)) {
		scan.lines++;
		const bool isHeld = undeclaring.holds(line);
		const bool isDeclaration = regex::matches(pattern, line);
		if(!isHeld) passedOver.clear();
		if(isHeld && isDeclaration) passedOver[scan.lines] = text::trimRight(line, "\r\n");
		if(isDeclaration && !isHeld) {
			const std::string declaration = text::trimRight(line, "\r\n");
			scan.found[scan.lines] = declaration;
			open = 0;
			if(opensHeader(declaration)) open = scan.lines;
			continue;
		}
		// A header goes on through a comment or a text among its parameters.
		if(open == 0) continue;
		std::string& header = scan.found[open];
		header = joined(header, line);
		if(isClosed(header) || scan.lines - open >= HEADER_LINES) open = 0;
	}
	if(!undeclaring.isLeftOpen()) return scan;
	for(const auto& [number, declaration] : passedOver) scan.found[number] = declaration;
	return scan;
}
