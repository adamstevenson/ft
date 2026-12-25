#pragma once
#include "ftResult.h"
#include "json.h"

#include <string>

// A read of ft_show whose answer is too long for one reply (replyBudget), made again for fewer lines or bytes: the
// first of them, for a whole file the declarations further down as well, and a note with the call that reads on.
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

	ftResult linesWithin(std::size_t room) const;
	ftResult bytesWithin(std::size_t room, long long first, long long last) const;
	// The last byte of a read that begins at first and shows about so many, less a character it would cut in two.
	long long endOfBytes(long long first, std::size_t count) const;
	// The answer for a part of what was asked, under the notes of the whole.
	ftResult part(const Strings& command) const;
	Strings clipFlags(std::size_t firstLine, std::size_t room) const;
	// "line 2 was cut to fit in this answer; bytes="40010-60000" reads the rest of it", without the bytes where the file
	// as it is stored does not hold the line as it is shown. Both lines begin with their number.
	std::string cutLineWords(const std::string& line, const std::string& shown) const;
	std::string readOnWords(long long shownTo, long long lastAsked) const;
	// Each declaration on a line of its own with its number, '' for a file with none.
	std::string declarations() const;
};
