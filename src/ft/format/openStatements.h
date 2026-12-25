#pragma once
#include "codeReader.h"
#include "lineBlock.h"

#include <deque>
#include <map>
#include <string>
#include <vector>

// The SQL statements sharedReading has open. Each ends at a ; outside its parentheses or, for a stored program or an
// if, at the end of its begin, and at the latest where the client sends what it has read.
class openStatements {
public:
	// Both must outlive it. found holds the statements, whose last line is set as each ends.
	openStatements(const lineViews& lines, std::vector<lineBlock>& found) : lines(&lines), found(&found) {}

	void open(codeReader& reader, std::size_t place);
	void readLine(codeReader& reader, std::size_t index);
	// Where the text ends, a statement left open ends at the last code.
	bool isAlike(const openStatements& other) const {
		return lastCode == other.lastCode && cases == other.cases && awaitsDeclarations == other.awaitsDeclarations
			&& nested == other.nested;
	}
	void join(const openStatements& other);
	bool isEmpty() const {
		return begun.empty() && plain.empty() && possiblePrograms.empty() && declaring.empty() && programs.empty();
	}
	void endText();

private:
	// One whose start is still read for whether a begin in it opens a block.
	struct begunStatement {
		std::size_t place;
		long long parentheses;
		std::string start;
	};
	// The places of statements by how many parentheses were open where they start.
	using placesByDepth = std::multimap<long long, std::size_t>;
	// The same by the indentation of the end that closes them.
	using placesByIndent = std::multimap<std::size_t, std::size_t>;

	// A procedure or function declared inside a statement, whose begin comes before that of the statement.
	struct nestedProgram {
		// ANNOUNCED until its IS or AS, without which a ; ends it; BEGUN once its block is open.
		enum class stage { ANNOUNCED, DECLARED, BEGUN };

		stage reached = stage::ANNOUNCED;
		// That of the end which closes its block.
		std::size_t indent = 0;

		bool operator==(const nestedProgram&) const = default;
	};

	const lineViews* lines;
	std::vector<lineBlock>* found;
	long long parentheses = 0;
	// The last line with code in it.
	std::size_t lastCode = 0;
	std::vector<begunStatement> begun;
	placesByDepth plain;
	placesByDepth possiblePrograms;
	// Programs in the declarations before their begin, of which none ends them. A package needs no begin.
	placesByIndent declaring;
	// Those whose block is open.
	placesByIndent programs;
	// Whether the line read last ended in IS, AS or DECLARE, so that the next shows whether declarations follow.
	bool awaitsDeclarations = false;
	// The innermost last.
	std::deque<nestedProgram> nested;
	// How many CASE are open, each of which takes an END.
	long long cases = 0;

	void readStarts(std::string_view line);
	// code is a line without its texts and comments, before the last line of code above it.
	void readDeclarations(const std::string& code, std::string_view before);
	void readNested(const std::string& code, std::string_view before);
	void readBegin(const std::string& code, std::string_view before);
	void readEnd(const std::string& code);
	// The statements that a begin may open a block in, which are taken out of begun and possiblePrograms.
	std::vector<std::size_t> takePossiblePrograms();
	std::vector<std::size_t> takeDeclaring();
	// indent is that of the line the begin starts, 0 where it ends one.
	void openPrograms(const std::vector<std::size_t>& places, std::size_t indent);
	std::size_t indentOf(std::size_t place) const;
	void endAtSemicolon();
	void endAll();
	void endFurtherIn(placesByIndent& statements, std::size_t indent);
	void endFrom(placesByDepth& statements);
	void end(std::size_t place);
};
