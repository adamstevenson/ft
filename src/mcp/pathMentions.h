#pragma once
#include "text.h"

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <unordered_set>

// Which of some paths the lines of a result name. A path is found as a whole word, written in full or relative to the
// base, with or without the slash that marks a folder: sub/a.txt does not name a.txt, nor a.txt.bak.
class pathMentions {
public:
	pathMentions(const Strings& paths, const std::string& base);

	std::unordered_set<std::string> in(const Strings& lines) const;

private:
	// Each way a path is written, with the path.
	std::map<std::string, std::string, std::less<>> forms;

	// The longest form the text starts with as a whole word, forms.end() for none.
	std::map<std::string, std::string, std::less<>>::const_iterator formAt(std::string_view text) const;
};
