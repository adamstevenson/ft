#include "numberList.h"

#include "regex.h"
#include "text.h"
#include "writtenNumber.h"

#include <algorithm>

namespace {
	// A comma alone may be that of 1,234.
	const std::string SEPARATOR = "~[,;]?\\s+|;~";

	bool isNumber(const std::string& item) {
		return writtenNumber::of(item).isNumber();
	}

	// The item when it is a number, those in it when commas join several, none when it holds anything else.
	Strings numbersIn(const std::string& item) {
		if(isNumber(item)) return {item};
		const Strings parts = text::split(",", item);
		if(std::all_of(parts.begin(), parts.end(), isNumber)) return parts;
		return {};
	}

	Strings itemsOf(std::string_view line) {
		return regex::split(SEPARATOR, line, -1, false);
	}
}

std::string numberList::onLines(const std::string& given) {
	const std::string line = text::trim(given, ", \t\r\n");
	if(line.empty() || text::contains(line, "\n") || isNumber(line)) return given;
	Strings numbers;
	for(const std::string& item : itemsOf(line)) {
		const Strings found = numbersIn(item);
		if(found.empty()) return given;
		numbers.insert(numbers.end(), found.begin(), found.end());
	}
	return text::join("\n", numbers);
}

bool numberList::holdsSeveral(std::string_view line) {
	std::size_t found = 0;
	for(const std::string& item : itemsOf(line)) found += numbersIn(item).size();
	return found > 1;
}
