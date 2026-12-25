#pragma once
#include <string_view>

// The passages of code a markdown text holds between two lines of ``` or ~~~. Asked line by line, in order.
class fencedPassages {
public:
	// Whether the line belongs to one, the fences themselves included.
	bool holds(std::string_view line);

private:
	// The character the open fence is made of, '\0' outside one, and how many of it there are.
	char mark = '\0';
	std::size_t width = 0;

	bool isClosedBy(std::string_view run, std::string_view rest) const;
};
