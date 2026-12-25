#pragma once
#include "fileSelection.h"

#include <string>

// What a hash comparison left out, so a copy under another name is not taken for absent: the files a name, size
// or type filter set aside in the folders given, or, for files given one by one, the other files of the folder
// they share. What an exclude leaves out was left out on purpose, so it is counted out on both sides.
class compareScope {
public:
	// "only the 3 files given were compared; ..." or "name x.jpg picked 2 of the 3 files under albums; ...", '' when
	// nothing was left out.
	static std::string note(const Strings& given, long long compared, const fileSelection& selection,
		const flagValues& flags);
};
