#pragma once
#include <ctime>
#include <string>
#include <sys/stat.h>

// The moment newer or older asks for: a date, an age, or the time of a file, that one to the nanosecond, as a build
// writes many files in the second of its marker.
class timeBound {
public:
	// A file is looked for in the folder the call works in.
	static timeBound from(const std::string& when, const std::string& flag);

	bool isBefore(const struct stat& status) const;
	bool isAfter(const struct stat& status) const;
	// The whole second, to be shown.
	long long second() const { return static_cast<long long>(moment.tv_sec); }

private:
	struct timespec moment;

	explicit timeBound(const struct timespec& moment) : moment(moment) {}
};
