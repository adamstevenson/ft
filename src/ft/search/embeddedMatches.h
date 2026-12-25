#pragma once
#include "literalMisses.h"

#include <string>
#include <string_view>

// Matches of a plain id that sit inside a longer word. Measured: a search for req-7f3a91 also matched
// req-7f3a91b, another request, and a trace across three services came out wrong.
class embeddedMatches {
public:
	// The pattern as given, '' for a search no hint reads; fixed when the search takes it as text whatever it holds.
	embeddedMatches(const std::string& pattern, const std::string& modifiers, bool fixed);

	bool watches() const { return !literal.empty(); }
	// A line the pattern matched.
	void add(std::string_view line, const linePlace& place);
	// As literalMisses::join() does.
	void join(const embeddedMatches& later, long long linesBefore);
	// Where the first match inside a longer word is, as linePlace::text() gives it; '' for none.
	std::string exampleKey() const;

	// Whether some of the matches, and at most half, sit inside a longer word: most of them doing so is what a
	// search for a prefix means. Half counts: one id and its look-alike in one file is 1 of 2.
	bool matters() const { return embedded > 0 && embedded * 2 <= matched; }
	// "1 of 4 matches is inside a longer word (req-7f3a91b, payments.log:89); word=true keeps whole words
	// only", remedy being the argument that does; '' when it does not matter.
	std::string words(const std::string& where, const std::string& remedy) const;
	// pattern="\breq-7f3a91\b": the pattern that keeps whole words, for a tool with no word parameter.
	std::string wholeWordPattern() const;

private:
	std::string literal;
	std::string whole;
	std::string around;
	long long matched = 0;
	long long embedded = 0;
	std::string word;
	keptPlace examplePlace;
};
