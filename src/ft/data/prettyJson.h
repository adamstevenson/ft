#pragma once
#include "jsonDocument.h"

#include <string>
#include <vector>

// The first lines of a value as Json::PRETTY writes it. The indentation of a value nested n deep adds up to the square
// of n, so what lies past those lines is counted and never written.
class prettyJson {
public:
	prettyJson(jsonValue value, std::size_t mostLines);

	// Each line with its line end.
	const std::string& text() const { return written; }
	std::size_t linesLeftOut() const;

private:
	// A list or an object, and how many of its items or fields have been written.
	struct container {
		bool isObject;
		// Each with its key, '' for the items of a list.
		std::vector<std::pair<std::string_view, jsonValue>> entries;
		std::size_t passed = 0;

		explicit container(jsonValue value);
	};

	std::size_t mostLines;
	std::size_t lines = 1;
	std::vector<container> unfinished;
	std::string written;

	bool isShown() const { return lines <= mostLines; }
	// A value that holds nothing whole, and of any other its opening bracket.
	void begin(jsonValue value);
	// The next value of the innermost container, or its closing bracket.
	void goOn();
	void breakLine();
	void add(std::string_view text);
};
