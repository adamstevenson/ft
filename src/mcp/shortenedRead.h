#pragma once
#include "ftResult.h"
#include "json.h"

#include <string>

// A read of ft_show whose answer is too long for one reply (replyBudget), cut to fewer lines or bytes: the first of
// those it holds, for a whole file the declarations further down as well, and a note with the call that reads on.
class shortenedRead {
public:
	// The read's own arguments, its path resolved, and its answer; paths print relative to shownBase.
	shortenedRead(const std::string& shownBase, const std::string& path, const Json& arguments, const ftResult& whole)
		: shownBase(shownBase), path(path), arguments(arguments), whole(whole) {}

	ftResult within(std::size_t bytes) const;

private:
	std::string shownBase;
	std::string path;
	Json arguments;
	ftResult whole;

	// within(), but for an answer that is not laid out as ft show lays one out, which is a failure.
	ftResult partWithin(std::size_t bytes) const;
	ftResult linesWithin(std::size_t room) const;
	// The header of the whole, with the levels of a log counted in the first count of its lines.
	std::string headerOfLines(const Strings& lines, std::size_t count) const;
	// The first line, cut to about so many bytes as ft show --clip cuts one, when it is longer.
	std::string cutLine(const std::string& line, std::size_t room) const;
	// Whole rows of a hex dump of the bytes from first to last.
	ftResult rowsWithin(std::size_t room, long long first, long long last) const;
	ftResult bytesWithin(std::size_t room, long long first, long long last) const;
	// The body that shows the bytes from first to end, with a note on those from there to last.
	ftResult bytesTo(long long first, long long end, long long last, const std::string& body) const;
	// The answer with another header and body, under the notes of the whole.
	ftResult part(const std::string& header, const std::string& body) const;
	// "line 2 was cut to fit in this answer; bytes="40010-60000" reads the rest of it", without the bytes where the file
	// as it is stored does not hold the line as it is shown, or was decoded. Both lines begin with their number.
	std::string cutLineWords(const std::string& line, const std::string& shown) const;
	std::string readOnWords(long long shownTo, long long lastAsked) const;
	// Each declaration on a line of its own with its number, '' for a file with none.
	std::string declarations() const;
};
