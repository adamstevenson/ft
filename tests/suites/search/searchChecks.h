#pragma once
#include "testCase.h"
#include "text.h"

#include <string>
#include <string_view>
#include <vector>

// What several files of the search suite share.
namespace searchChecks {
	// ft answers with these words within so many seconds.
	void answersWithin(testCase& test, const std::string& label, double seconds, const Strings& arguments,
		std::string_view words);
	// The words of several lists in one.
	Strings joined(const std::vector<Strings>& parts);

	// Sixty lines, with an ERROR after every third.
	std::string errorLog();
	// A text in UTF-16, after its byte order mark.
	std::string inUtf16(std::string_view text);
	std::string inBigEndianUtf16(std::string_view text);
	std::string inBase64(std::string_view bytes);
	// With - and _ for + and /.
	std::string inBase64Url(std::string_view bytes);
}
