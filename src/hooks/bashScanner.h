#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A piece of a text, from its first byte to the one after its last.
struct textSpan {
	std::size_t start = 0;
	std::size_t end = 0;
};

struct hereDoc {
	std::size_t call = 0;
	// The << with its word.
	textSpan opener;
	std::string word;
	// Bash runs nothing in the text of one whose word is quoted.
	bool isQuoted = false;
	// Whether the word is one text in quotes, 'EOF' and not 'EO'F.
	bool isOneQuotedText = false;
	bool allowsTabs = false;
	bool isEnded = false;
	// Its lines, and where the line after the one that ends it starts.
	textSpan text;
	std::size_t next = 0;
	// Each $(...) and `...` in the text, when they could all be read.
	std::vector<textSpan> runs;
	bool isReadable = true;
};

// One program with its arguments, or whatever else stands between two operators.
struct shellCall {
	textSpan range;
	// As they are written, less the redirections.
	std::vector<textSpan> words;
	// Each $(...), <(...) and `...` in it, but not those in one of these.
	std::vector<textSpan> runs;
	std::vector<std::size_t> hereDocs;
	// The call in whose $(...) or `...` it stands.
	std::optional<std::size_t> outer;
	// Those it shares a | with.
	std::optional<std::size_t> previous;
	std::optional<std::size_t> next;
	// Whether it has a > of any kind, and the files that get something by one.
	bool isWritingFile = false;
	std::vector<textSpan> filesWritten;
	// Which of the words is the program that runs in the end; bashReading finds it.
	std::size_t program = 0;
	// Whether it was read up to its end.
	bool isWhole = false;
};

struct bashParts {
	std::vector<shellCall> calls;
	std::vector<hereDoc> hereDocs;
	std::vector<textSpan> comments;
	// Whether every place of the text was understood.
	bool isWhole = true;
};

// Tells the parts of a text that bash reads as commands: calls, quoted texts, comments and here-docs. It goes over the
// text once. Where it cannot tell how bash goes on, as behind a quote that nothing closes, it stops: what follows has
// no parts, the calls and here-docs of the command it is in are not whole, and the comments there are none.
class bashScanner {
public:
	bashScanner(std::string_view text, bashParts& parts) : text(text), parts(parts) {}

	void readCommands(textSpan region);
	// Finds what bash runs in the text of a here-doc whose word is not quoted.
	void readRunsOf(std::size_t hereDocIndex);

	// A word that may stand before the program of a call, as "then" or "!".
	static bool isReserved(std::string_view word);

private:
	enum class place { commands, group, array, pattern, condition, subscript, quotes, braces, arithmetic, hereDocText };
	enum class holder { none, call, hereDoc };
	enum class redirection { none, reading, writing, duplicating };
	// Where in the patterns of a case it is: at none, before the first word of one, or behind it.
	enum class casePattern { none, starting, begun };
	// What was read of a ${...}: its name, a sign behind that, a pattern, or a word as in ${name:-word}.
	enum class braced { name, sign, pattern, word };

	// What holds a $(...): a call or the text of a here-doc.
	struct runHolder {
		holder kind = holder::none;
		std::size_t index = 0;
	};

	struct frame {
		place kind = place::commands;
		std::size_t start = 0;
		// A $(...), <(...) or `...`, and what holds it.
		bool isRun = false;
		runHolder openedIn;
		// The call that holds the $(...) this is in.
		std::optional<std::size_t> outer;
		// What holds a $(...) that opens here.
		runHolder current;
		std::optional<std::size_t> call;
		std::optional<std::size_t> wordStart;
		// Only the first [ of a word can be that of name[...], so the word is looked through once.
		bool hasBracketInWord = false;
		std::optional<std::size_t> lastCall;
		bool isAtProgram = true;
		bool isNamingFunction = false;
		// What the next word is the file of.
		redirection target = redirection::none;
		bool isAfterPipe = false;
		bool isInQuotes = false;
		bool isInHereDoc = false;
		// In a [[ ]], whether the word behind a =~ comes or is being read.
		bool isAtExpression = false;
		std::size_t openCases = 0;
		// Of a case: how many words, its own and "in", stand before its patterns.
		std::size_t wordsToPattern = 0;
		casePattern pattern = casePattern::none;
		braced part = braced::name;
		std::size_t openBrackets = 0;
	};

	// How many parts there were before a region was read.
	struct partCounts {
		std::size_t calls;
		std::size_t hereDocs;
		std::size_t comments;
	};

	std::string_view text;
	bashParts& parts;
	std::size_t at = 0;
	// The end of the region, or the ` that closes the one it is in.
	std::size_t limit = 0;
	std::size_t regionEnd = 0;
	bool isInBackticks = false;
	bool isLost = false;
	std::vector<frame> frames;
	// The here-docs whose text is still to come, for the region and each $(...) that is open in it.
	std::vector<std::vector<std::size_t>> pending;
	std::size_t pendingCount = 0;

	void read(textSpan region, const frame& base);
	partCounts counts() const;
	std::size_t startOfUnread() const;
	void giveUpFrom(std::size_t start, const partCounts& before);
	void step();
	void stepInCommands();
	void stepInArray();
	void stepInPattern();
	void stepInCondition();
	void stepInSubscript();
	void stepInQuotes();
	void stepInBraces();
	void stepInArithmetic();

	char following(std::size_t distance = 1) const;
	void pass(std::size_t count);
	void passSingleQuotes();
	void passQuotesInExpansion();
	void passEscapedQuotes();
	void passComment();
	void readWordPart();
	void readSquareBracket();
	void noteLetterInBraces();
	void readDollar();
	void readExpansion();

	void push(place kind);
	void openRun(std::size_t length);
	void closeRun();
	void openBackticks();
	void closeBackticks();
	void openBracket();
	void openBracketInWord();
	void closeBracket();
	bool isFunctionBracket() const;
	bool isAtEndOfCondition() const;
	void endWordOfCondition();
	std::string_view wordSoFar() const;

	void beginCall();
	void beginWord();
	void endWord();
	void noteWord(std::string_view word);
	void noteWordOfCase(std::string_view word);
	void noteTarget(textSpan word);
	void endClause();
	void endCall();
	void endPipeline();
	void endLine();
	void readAmpersand();
	void readBar();
	void readAngle();
	void beginRedirection(redirection kind);

	void readHereDocOpener();
	bool readHereDocWord(hereDoc& opened);
	void readHereDocTexts();
	void findTextOf(hereDoc& opened);
};
