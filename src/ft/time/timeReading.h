#pragma once
#include "text.h"

#include <optional>
#include <string>

// A time as ft time was given it.
class timeReading {
public:
	struct reading {
		long long epoch = 0;
		// Past the epoch second, 0 to 999999.
		long long microseconds = 0;
		// How the text was read, none when it needed no explaining.
		Strings notes;
		// The zone it was read in because it named none, else ''.
		std::string assumed;
	};

	// A relative phrase counts from now, an epoch second.
	static reading of(const std::string& given, const std::string& assumedZone, long long now);

private:
	static std::optional<reading> unitEpoch(const std::string& text);
	static reading ofEpoch(const std::string& digits, const std::string& text, const std::string& unit);
	static reading ofWords(const std::string& text, const std::string& assumedZone, long long now);
	[[noreturn]] static void refuse(const std::string& text, std::size_t stoppedAt);
};
