#pragma once
#include "linkChain.h"

#include <string>

// The links a listing met, for its count: "3 symlinks (1 broken, 2 looping) not counted as files", the states only
// when nothing is found at the end of some.
class linkTally {
public:
	void add(const linkChain& chain);
	long long count() const { return links; }
	std::string label() const;

private:
	long long links = 0;
	long long broken = 0;
	long long looping = 0;
	long long hidden = 0;
};
