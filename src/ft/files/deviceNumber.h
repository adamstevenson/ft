#pragma once
#include <string>
#include <sys/types.h>

// A device number as the kernel prints it in /proc/locks: major:minor in hex.
class deviceNumber {
public:
	static std::string text(dev_t device);
};
