#pragma once
#include "text.h"

#include <string>
#include <string_view>

// The elements of a markup that differ from the rest, by their names in lower case.
struct tagNames {
	// Those that never have an end, and those whose end may be left out.
	Strings voids = {};
	Strings unclosed = {};
	// Those that hold a script, a style or plain text, in which a < opens nothing.
	Strings raw = {};
};

// Reads the lines of a markup in order and tells a listener of its tags, comments, <?...?> and <!...>. What stands
// inside comments, CDATA and quoted attributes is no tag.
class tagScanner {
public:
	// A line and a place in it, both counted from 0.
	struct place {
		std::size_t line = 0;
		std::size_t at = 0;

		bool operator==(const place&) const = default;
	};

	struct piece {
		// The element's name in lower case, '' for what is no element.
		std::string name;
		// From the < of its opening tag to past the > of its closing one, and what stands between the two tags.
		place start;
		place end;
		place contentStart;
		place contentEnd;
	};

	class listener {
	public:
		virtual ~listener() = default;
		// An element whose content follows; its end is not known yet.
		virtual void opened(piece element) = 0;
		// A closing tag, from its < to past its >.
		virtual void closed(const std::string& name, place start, place end) = 0;
		// An element without content, or what is no element.
		virtual void passed(const piece& whole) = 0;
	};

	// The names must outlive it.
	explicit tagScanner(const tagNames& names, std::size_t firstLine = 0) : names(names), lineNumber(firstLine) {}

	// The first line may be read from a place inside it.
	void readLine(std::string_view line, listener& told, std::size_t at = 0);
	// Whether the line read last ended inside the tag that starts at a place.
	bool isInTagFrom(place start) const { return isInTag && current.start == start; }
	// Whether both, at the end of a line, read all that follows alike.
	bool isAlike(const tagScanner& other) const;

private:
	const tagNames& names;
	std::size_t lineNumber;
	// The tag or other piece being read.
	piece current;
	bool isInTag = false;
	// The quote of the attribute being read; '\0' outside one.
	char quote = '\0';
	// What ends the comment, CDATA or <?...?> being read; '' outside one.
	std::string mark;
	// The element whose script, style or plain text is being read; '' outside one.
	std::string rawName;

	// Each reads on from a place in the line and gives the place after what it read, npos for the end of the line.
	std::size_t readContent(std::string_view line, std::size_t at, listener& told);
	std::size_t readTag(std::string_view line, std::size_t at, listener& told);
	std::size_t readClosingTag(std::string_view line, std::size_t at, listener& told);
	std::size_t readToMark(std::string_view line, std::size_t at, listener& told);
	std::size_t readRaw(std::string_view line, std::size_t at);
	void endTag(listener& told, bool isSelfClosing, place end);
};
