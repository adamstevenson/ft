#pragma once
#include <cstddef>
#include <string_view>

// The #if, #else and #endif of C and the languages that took them over. The compiler reads one of the alternatives
// between them, so for the code around them only the brackets of the first that holds any lines count.
namespace conditionalCode {
	enum class directive { NONE, IF, ELSE, ENDIF, BLANK };

	// ELSE stands for each line that begins another alternative, BLANK for one that holds nothing.
	directive of(std::string_view line);
}

// Passes over all alternatives but the one that code being read is in.
class laterAlternatives {
public:
	// Takes the next line, which starts in no text or comment, and tells whether it belongs to one of them.
	bool hold(std::string_view line);
	bool operator==(const laterAlternatives&) const = default;

private:
	// Whether nothing but blank lines has come since an #if, or since an #else after such an #if.
	bool isStillEmpty = false;
	// The #if that are open from the one whose alternatives are passed over on, 0 outside them.
	std::size_t openConditions = 0;
};
