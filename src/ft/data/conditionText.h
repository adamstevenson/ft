#pragma once
#include "text.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>

// The text of a where, gone through once from left to right however long it is. Nothing cuts a quoted value, or the
// [a,b], {1,3} or (a|b) of a regex. Quotes stand around a whole value, after its operator and before a joiner or the
// end; the apostrophe of O'Brien is none.
class conditionText {
public:
	// What stands between two conditions, with the blanks around it.
	enum class joiner {
		// && joins two conditions wherever it stands; no value holds it.
		AND_SIGN,
		COMMA_OR_AND,
		// The same with &&, but no comma that has a blank on neither side: the value of an access-log field may hold
		// one.
		SPACED,
		COMMA,
		BLANKS,
		// || or "or", which asks for either of the two.
		EITHER
	};

	// One condition: name=value.
	struct parts {
		std::string name;
		// = != ~ !~ > < >= or <=, where == is = and =~ is ~.
		std::string op;
		std::string value;
	};

	explicit conditionText(const std::string& text);

	// The pieces between the joiners, trimmed, the empty ones left out.
	Strings pieces(joiner between) const;
	// The same with the empty ones, so that the joiners between any two can be told.
	Strings allPieces(joiner between) const;
	// The names that stand after a blank and before an operator: each reads as one more condition.
	Strings innerNames() const;

	// Nothing for a text that is no condition.
	static std::optional<parts> partsOf(std::string_view text);
	// The value without the quotes around it, if it has them.
	static std::string unquoted(const std::string& value);

private:
	std::string text;
	static constexpr std::string_view CLOSERS = "\"']})";
	// Where each of them stands last, npos for one that is not there. What opens past that is never closed, and the
	// text after it is not searched again for each.
	std::array<std::size_t, CLOSERS.size()> lastClosers;

	bool isClosedAfter(char closer, std::size_t at) const;
	// How many bytes from here on nothing cuts, 0 for none.
	std::size_t wholeLength(std::size_t at) const;
	std::size_t quotedLength(std::size_t at) const;
	std::size_t joinerLength(std::size_t at, joiner between) const;
	// The joiner with the blanks around it when it stands here; a word needs a blank on either side.
	std::size_t signLength(std::size_t at, std::string_view sign) const;
	std::size_t wordLength(std::size_t at, std::string_view word) const;
	std::size_t blanksAt(std::size_t at) const;
};
