#pragma once
#include <string>

// The parts of a long file that a turn wrote, as they stand in it now. What an edit put in may begin or end in the middle
// of a line, so on its own it reads as broken code.
class editedParts {
public:
	// "12:text" for each line that holds something written and those around it, with "..." for lines left out. '' when no
	// place of the text can be told, as it is gone again or stands all over the file.
	static std::string of(const std::string& content, const std::string& written);
};
