#pragma once
#include <string>
#include <string_view>

// The line breaks of each kind in text given in pieces. A CRLF split across two pieces is one break.
class lineBreaks {
public:
	static lineBreaks in(std::string_view text);

	// The piece holds a byte or more.
	void add(std::string_view piece);

	long long crlf() const { return pairs; }
	// Those that are no part of a CRLF.
	long long lf() const { return lineFeeds - pairs; }
	long long cr() const { return carriageReturns - pairs; }
	long long total() const { return lineFeeds + carriageReturns - pairs; }
	bool endsWithBreak() const { return last == '\n' || last == '\r'; }
	// "no line breaks", "LF line endings", "mixed line endings (3 LF, 1 CRLF)".
	std::string described() const;

private:
	long long lineFeeds = 0;
	long long carriageReturns = 0;
	long long pairs = 0;
	char last = '\0';
};
