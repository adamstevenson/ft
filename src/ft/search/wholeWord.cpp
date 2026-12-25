#include "wholeWord.h"

const std::string wholeWord::CHARACTER = "[\\w\\p{L}\\p{M}]";

std::string wholeWord::pattern(const std::string& source) {
	return "(?<!" + CHARACTER + ")(?:" + source + ")(?!" + CHARACTER + ")";
}
