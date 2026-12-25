#pragma once
#include <string>

// Numbers as text, and rounding.
namespace numbers {
	// Halves away from zero, judged on the decimal the value prints as: 1.005 at 2 places is 1.01.
	double rounded(double value, int places = 0);
	// Up to 14 significant digits, as a sentence shows a number: 0.3, 1500, 1.0E+25.
	std::string shown(double value);
	// The fewest digits that read back as the same value, as JSON carries it.
	std::string exact(double value);
	// "1,234,567.89"
	std::string grouped(double value, int decimals = 0, const std::string& point = ".",
		const std::string& separator = ",");
	std::string grouped(long long value);
	// A rounded value without trailing zeros: 2, 1.5.
	std::string roundedText(double value, int places);
}
