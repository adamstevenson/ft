#pragma once
#include <string>
#include <string_view>

// Where an anchor's line and the file's line stop being alike. An anchor that is only a part of the line is laid beside
// that part.
class lineParting {
public:
	// "first difference at character 27: '\"$`;' in the anchor, '"$`;' in the file". The text from there on is shown for
	// each, since two long lines that differ by one backslash are read as the same line; where a backslash is the
	// difference, how JSON writes one is said too, where blanks are, how many, and a look-alike is named.
	static std::string words(std::string_view anchorLine, std::string_view fileLine);
	// A line as a message shows it, cut where it is longer than any that is copied by hand.
	static std::string quotable(std::string_view line);
	// "3 tabs + 1 space" for a run of whitespace.
	static std::string blankWords(std::string_view run);
};
