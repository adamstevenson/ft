#pragma once
#include "codeReader.h"
#include "conditionalCode.h"
#include "lineBlock.h"
#include "openDeclarations.h"

#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

// Pairs the { and } of a text, handed over character by character as codeReader shows it. Each pair starts where the
// statement that opens the block does: its { may stand on a line of its own, or below parameters written over several.
class bracePairs {
public:
	// Both must outlive it.
	bracePairs(const lineViews& lines, const codeLexis& lexis)
		: lines(lines), lexis(lexis), isStyleSheet(lexis.hasPlainUrls && !lexis.isInPages) {}

	// What the line to be started next says of the code after it. Each alternative is read on its own, and the code
	// after them goes on where the first with any lines ended.
	void meet(conditionalCode::directive directive);
	void startLine(std::size_t index, bool isInText);
	void take(char character);
	// In the order they close, without those that belong to the header of another: {a, b} in function({a, b}) {.
	std::vector<lineSpan> found() &&;

private:
	// What stands between two brackets, or the whole text.
	struct enclosure {
		char opening;
		// The first line of the statement that opens it, and of the one in it that has not ended.
		std::size_t header;
		std::size_t statement = text::npos;
		// How many pairs had closed before it opened.
		std::size_t closedBefore = 0;
		// The same for the first parentheses that have closed in that statement since a { last opened in it.
		std::size_t parameters = text::npos;
		// The places of the pairs that belong to its header.
		std::vector<std::size_t> inHeader = {};
	};

	// What the brackets read so far leave open.
	struct position {
		std::vector<enclosure> open = {{'{', 0}};
		std::size_t openBraces = 0;
		initializerReader initializers;
		// The last character taken, and its line.
		char last = '\0';
		std::size_t lastLine = 0;
	};

	// An #if that is open.
	struct condition {
		// Whether any alternative so far holds a line.
		bool hasCode = false;
		// The end of the first that does, nothing while it is being read.
		std::optional<position> firstEnd;
	};

	const lineViews& lines;
	const codeLexis& lexis;
	const bool isStyleSheet;
	std::vector<lineSpan> pairs;
	std::vector<bool> isInHeader;
	// The places of the pairs by their first line, without those that a header took.
	std::unordered_map<std::size_t, std::vector<std::size_t>> pairsFrom;
	// The places of those that are a value on the line being read: {} in {a: {}, b: {.
	std::vector<std::size_t> valuesOnLine;
	position now;
	std::vector<condition> conditions;
	std::size_t line = 0;
	bool isAtLineStart = false;

	// Whether its parts are parameters or items, set apart by commas and not by lines.
	bool isList(const enclosure& around) const { return around.opening != '{' && !lexis.isShell; }
	void leaveUnclosed();
	bool startsStatement(char character) const;
	bool isAfterLabel() const;
	bool isAfterAttribute(char character) const;
	bool isInTag(std::string_view statement) const;
	bool isShellFunction() const;
	void findValue(char character);
	void openBracket(char character);
	std::vector<std::size_t> takeFromHeader(std::size_t header);
	void closeParentheses();
	void closeBrace();
	void addPair(const enclosure& added);
};
