#pragma once
#include <string>

// A moment a flag names: an age back from now (45s, 30m, 2h, 3d, 2w), a date or time in words or
// figures, or a file whose modified time to use.
class pastMoment {
public:
	static long long from(const std::string& when, const std::string& flag);
	// "2026-12-08 13:02:11 (2h05m ago)": a date a reader can place and an age they can weigh.
	static std::string shown(long long time);
};
