#include "inexactNumbers.h"

#include "regex.h"

#include <algorithm>

namespace {
	const std::string INEXACT = "~\\d[\\d.]{16,}(?:[eE][+-]?\\d+)?|\\d[\\d.]*[eE][+-]?\\d{3,}~";
}

Strings inexactNumbers::in(const std::string& json) {
	Strings numbers;
	for(const regex::match& found : regex::all(INEXACT, json)) numbers.push_back(found[0]);
	std::sort(numbers.begin(), numbers.end());
	return numbers;
}
