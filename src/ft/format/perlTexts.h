#pragma once
#include <cstddef>
#include <string_view>

// The texts of Perl that no quote sets apart. Each function gives the place of the last character of one that opens at a
// place of a line, the place itself when none opens there or it does not end on the line: read as code, the brackets
// around a longer text still close each other.
namespace perlTexts {
	// /.../, asked at a / that does not divide.
	std::size_t lastOfPattern(std::string_view line, std::size_t at);
	// q{...}, qw(...), m#...#, s/.../.../ and the like, asked at any character.
	std::size_t lastOfQuoted(std::string_view line, std::size_t at);
}
