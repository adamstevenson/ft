#include "gitChange.h"

#include "orderedMap.h"

std::string gitChange::word(char letter) {
	static const orderedMap<char, std::string> WORDS = {{'M', "modified"}, {'A', "added"}, {'D', "deleted"},
		{'R', "renamed"}, {'C', "copied"}, {'T', "type changed"}};
	return WORDS.get(letter);
}

std::string gitChange::conflict(const std::string& letters) {
	static const orderedMap<std::string, std::string> WORDS = {{"DD", "both deleted"}, {"AU", "added by us"},
		{"UD", "deleted by them"}, {"UA", "added by them"}, {"DU", "deleted by us"}, {"AA", "both added"},
		{"UU", "both modified"}};
	return WORDS.get(letters);
}
