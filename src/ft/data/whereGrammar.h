#pragma once
#include "text.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

// The conditions ft table and ft json filter by, and the access-log fields of tally and stats: name=value (or
// name==value), name!=value, name~regex (or name=~regex), name!~regex and name>number (also <, >=, <=). One line may
// join several with &&, a comma, "and" or spaces alone; every one must hold.
class whereGrammar {
public:
	static constexpr const char* SYNTAX = "name=value, name~regex or name>number, several joined by a comma, && or and";

	using nameTest = std::function<bool(const std::string&)>;

	struct condition {
		std::string name;
		// = != ~ !~ > < >= or <=
		std::string op;
		// The text compared with, a regex with its delimiters.
		std::string value;
		// The value as the number > < >= and <= compare with; nothing for a text.
		std::optional<double> number;
	};

	// The conditions one line holds, each as its text. && always splits the line; a comma or "and" splits a piece when
	// every part is a condition on a name isName knows, and spaces alone when every word is a condition. A line asking
	// for either of two conditions, or one with a second condition left inside a value, is refused: read as it stands
	// it matches nothing, and that reads as an answer.
	static Strings conditionsIn(const std::string& line, const nameTest& isName);
	// Any name a condition can give, for a reader with no fixed set of names (ft json's keys).
	static bool anyName(const std::string& name);
	// The name a piece of text tests, or '' when it is no condition.
	static std::string nameIn(const std::string& text);
	// nameWord says what the name is (column, key) in the refusal of a condition that cannot be read.
	static condition parsed(const std::string& text, const std::string& nameWord);

	enum class outcome {
		HOLDS, FAILS,
		// A text that a condition compares with a number. An empty cell just fails.
		NOT_A_NUMBER,
		// PCRE gave up on it, so nobody knows.
		UNCHECKED
	};

	static outcome judged(std::string_view cell, const condition& condition);
	// Whether a number stands to another as = != > < >= or <= says.
	static bool compares(double actual, const std::string& op, double bound);
	// Whether a cell that = tells apart from the condition's value is the same number written otherwise: 1,200 for
	// 1200.
	static bool isSameNumber(std::string_view cell, const condition& condition);
};

// The cells one condition met that an answer has to speak of: those it could not judge, none of which passes, and those
// that = and != judge by their text where > and < would take their number.
class notedCells {
public:
	// Judges a cell, counts it if it is one of these, and answers whether it passes.
	bool passes(std::string_view cell, const whereGrammar::condition& condition);
	// "amount>50: 2 cells are not numbers, so it does not hold there", and those PCRE gave up on; text is the condition
	// as it was given, and one and many name a cell.
	Strings words(const std::string& text, const whereGrammar::condition& condition, const std::string& one,
		const std::string& many) const;

private:
	long long texts = 0;
	long long unchecked = 0;
	long long sameNumbers = 0;
	// The first of the sameNumbers.
	std::string sameNumber;

	std::string sameNumberWords(const whereGrammar::condition& condition, const std::string& one,
		const std::string& many) const;
};
