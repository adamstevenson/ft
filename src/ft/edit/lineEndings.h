#pragma once
#include <deque>
#include <string>
#include <string_view>

// The line endings of a text that is held with \n alone while it is edited: a line left alone gets its own back, and
// new lines take those of the lines they replace, in turn, further ones that of the last.
class lineEndings {
public:
	// The ending of the line an offset in a file's bytes is in; for a last line without one, that of the line before.
	static std::string_view at(std::string_view bytes, std::size_t offset, std::string_view otherwise);
	// New text with this ending on every line that does not have it yet.
	static std::string withEnding(const std::string& text, std::string_view ending);

	// The ending for a text that has no line break to go by.
	explicit lineEndings(std::string_view usual) : isLastCrlf(usual == "\r\n") {}

	// Of the next line read; '' for one that has none.
	void add(std::string_view ending);
	// The next piece of the text, which is not edited, as it was in the file.
	std::string restored(std::string_view text);
	// What goes in the place of the next piece of the text.
	std::string inPlaceOf(std::string_view replaced, std::string_view replacement);

private:
	// Whether each line still to be written ends in \r\n.
	std::deque<bool> areCrlf;
	bool isLastCrlf;

	bool next() const;
	bool take();
};
