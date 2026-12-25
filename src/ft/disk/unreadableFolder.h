#pragma once
#include "text.h"

#include <string>

// A folder a walk could not look inside, named with its mode and what that lets this user do: one's own of mode 0311
// is entered but not listed, 0600 listed but not entered, 0000 neither.
class unreadableFolder {
public:
	// "logs/old/ (mode 0311: entered, not listed), /root/ (mode 0700, owned by root: not entered, not listed)"
	static std::string listed(const Strings& folders);
	// Whether this user may enter the folder (its x permission), so its entries can be looked at. Judged by
	// the mode, not by trying an entry: an empty folder has none to try.
	static bool canEnter(const std::string& folder);
	// "listed, not entered" from the permissions this user has, '' when they cannot be read.
	static std::string accessWords(const std::string& folder);
};
