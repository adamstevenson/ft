#pragma once
#include <string>

// Machine memory from /proc/meminfo, in bytes; all 0 when it cannot be read.
struct memoryInfo {
	long long total = 0;
	long long available = 0;
	long long swapTotal = 0;
	long long swapFree = 0;

	static memoryInfo read();

	// "memory: 2.1GB of 16.0GB available (13%); swap 0B of 2.0GB used."
	std::string sentence() const;
	// Whether so little is available that the kernel's OOM killer is close to choosing a victim.
	bool isNearOom() const;
	// The facts behind the sentence, one "name TAB bytes" record each.
	std::string records() const;
};
