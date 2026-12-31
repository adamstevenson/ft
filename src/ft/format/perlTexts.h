#pragma once
#include <cstddef>
#include <string_view>

// The texts of Perl that no quote sets apart, which may run over several lines.
namespace perlTexts {
	// Where reading a text has come to.
	struct reading {
		// The marks around the part being read, '\0' outside one.
		char opening = '\0';
		char closing = '\0';
		// How many brackets like its own are open in it.
		std::size_t nested = 0;
		// Whether another part follows, as in s{...}{...}.
		bool hasSecond = false;

		bool isOpen() const { return closing != '\0' || hasSecond; }
		bool operator==(const reading&) const = default;
	};

	// What opens at a place of a line, its first part still to be read from the place given on; nothing open for none.
	struct opened {
		reading text = {};
		std::size_t start = 0;
	};

	// /.../, asked at a / that does not divide.
	opened patternAt(std::size_t at);
	// q{...}, qw(...), m#...#, s/.../.../ and the like, asked at any character.
	opened quotedAt(std::string_view line, std::size_t at);
	// The place of the last character of an open text on this line, the line's size when it goes on below.
	std::size_t readOn(std::string_view line, std::size_t at, reading& text);
}
