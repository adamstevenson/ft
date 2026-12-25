#pragma once
#include <string_view>

// The order of two numbers by the digits they are written with, however many those are. Two long ids next to each other
// read as the same double, and so do two numbers past its range (1e400).
class decimalOrder {
public:
	// Below 0 when the left one is less, 0 when both are the same number, else above 0. Either is written in a form
	// that writtenNumber or JSON knows.
	static int of(std::string_view left, std::string_view right);
};
