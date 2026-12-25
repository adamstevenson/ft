#pragma once
#include "batchSegments.h"
#include "textEdit.h"

#include <string>
#include <string_view>
#include <vector>

// The lines of a file while edits change its text: the number each had in the file, which an address or a hint names,
// and the line ending it goes back with. The text itself has \n alone.
class lineHistory {
public:
	// Where a line of a text starts, 1-based; its end past the last one.
	static std::size_t offsetOf(const std::string& text, long long line);

	// Of a text whose lines nothing asks for.
	lineHistory() = default;
	explicit lineHistory(std::string_view bytes);

	bool hasCrlf() const;

	// Takes in edits of the text, in the order of their places. New lines take the endings of those they replace, in
	// turn, further ones that of the last. Lines replaced by their address, or by another number of lines, have no
	// number of their own any more. One replaced by one keeps it for a hint, but no address is to take it again.
	void change(const std::string& text, const std::vector<textEdit>& edits, bool isByAddress);
	// Where the file's lines are in the text; refused when an edit has changed one of them.
	lineAddress placeOf(const lineAddress& address) const;
	// The line in the text nearest below the file's line; for one past the file's end, as far past the text's.
	long long placeOf(long long line) const;
	// The text with each line's ending as in the file.
	std::string bytesOf(std::string text) const;

private:
	struct line {
		long long number;
		bool isChanged;
		bool isCrlf;
	};

	std::vector<line> lines;
	long long total = 0;

	std::vector<line>::const_iterator firstFrom(long long number) const;
	// The lines, so many, that an edit puts in the place of those it took.
	static std::vector<line> replacing(const std::vector<line>& taken, std::size_t count);
	// The lines an edit took, as many as it puts in their place: changed are those that read otherwise now.
	static std::vector<line> changedWhereOther(std::vector<line> taken, std::string_view removed,
		std::string_view replacement);
};
