#pragma once
#include "codeReader.h"
#include "conditionalCode.h"
#include "lineBlock.h"

#include <map>
#include <utility>
#include <vector>

// Which lines go on with others, looked for once however many ask.
class codeLines {
public:
	codeLines(const lineViews& lines, const codeLexis& lexis)
		: lines(lines), lexis(lexis), reader(lexis), fromTop(lexis) {}

	// The first line after index that is neither blank nor a comment, as many as there are lines for none. Asked for
	// lines in order.
	std::size_t after(std::size_t index);
	// The last line of the macro this one starts: those that a \ at the end of the one before or a comment left open
	// there joins to it. Asked for lines in order too.
	std::size_t lastOfMacro(std::size_t index);
	// Whether the line stands in Perl's documentation. Asked for lines in order too.
	bool isInPod(std::size_t index);

private:
	const lineViews& lines;
	const codeLexis& lexis;
	const codeReader reader;
	std::size_t next = 0;
	std::size_t macroEnd = 0;
	// Has read the code of so many lines.
	codeReader fromTop;
	std::size_t readCount = 0;
	bool isPodOpen = false;
};

// Tells of the braces in the header of a C++ constructor, read character by character, whether they give a member its
// value, as in : size{0}, or open the body.
class initializerReader {
public:
	void take(char character);
	// Whether the list between the parameters and the body has begun and the body has not. The statements of a lambda
	// in it are none of its values.
	bool isInList() const { return isReading && lambdaBraces == 0; }
	// Whether the character taken last belongs to a value in braces.
	bool isInValue() const { return valueBraces > 0 && (lambdaBraces == 0 || valueBraces == lambdaBraces); }
	bool operator==(const initializerReader&) const = default;

private:
	bool hasParameters = false;
	bool isReading = false;
	// The : before the last character. Two of them join names.
	int colons = 0;
	long long parentheses = 0;
	long long valueBraces = 0;
	// Of the value braces those open inside the body of a lambda, that of the body included, 0 outside one.
	long long lambdaBraces = 0;
	// Whether a [...] that starts a value has come and the { of the lambda has not, and the brackets open since.
	bool isInLambdaHeader = false;
	long long headerBrackets = 0;
	char last = '\0';

	void readName(char character);
	void readValue(char character, bool opensLambda);
	// Takes a character that may belong to the header of a lambda, and tells whether it opens the body.
	bool endsLambdaHeader(char character, char before);
};

// The declarations sharedReading has open in a language with braces. Each ends where its own braces and parentheses are
// closed and nothing carries it on; one that never does stays as found has it.
class openDeclarations {
public:
	// All of them must outlive it.
	openDeclarations(const lineViews& lines, const codeLexis& lexis, codeLines& code, std::vector<lineBlock>& found)
		: lines(&lines), lexis(&lexis), code(&code), found(&found) {}

	void open(codeReader& reader, std::size_t place);
	void readLine(codeReader& reader, std::size_t index);
	bool isAlike(const openDeclarations& other) const {
		return last == other.last && header == other.header && passedOver == other.passedOver;
	}
	void join(const openDeclarations& other);
	bool isEmpty() const { return levels.empty(); }
	void endText() {}

private:
	// How many parentheses were open where a declaration starts, and how far in its line is: those alike in both end
	// together.
	using start = std::pair<long long, std::size_t>;
	using placesByStart = std::map<start, std::vector<std::size_t>>;

	// The declarations that start inside the same number of braces.
	struct level {
		// Those open outside deeper braces: a body may hold a lone ( in a pattern.
		long long parentheses = 0;
		placesByStart withoutBody;
		placesByStart withBody;
	};

	const lineViews* lines;
	const codeLexis* lexis;
	codeLines* code;
	std::vector<lineBlock>* found;
	std::map<long long, level> levels;
	long long braces = 0;
	char last = '\0';
	initializerReader header;
	laterAlternatives passedOver;

	void take(char character);
	void count(long long parentheses);
	void giveBodies();
	void forgetParameters();
	static void move(placesByStart& from, placesByStart::iterator which, placesByStart& to);
	void endAfter(std::size_t index);
	void endAmong(placesByStart& places, long long parentheses, bool haveBody, std::size_t index);
	// Whether the lines after index belong to such a declaration too, once nothing in it is open.
	bool isCarriedOn(std::size_t index, bool hasBody, std::size_t indent) const;
};
