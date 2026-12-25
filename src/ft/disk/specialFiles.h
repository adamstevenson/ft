#pragma once
#include "orderedMap.h"

#include <string>
#include <sys/stat.h>

// The pipes, sockets and devices a listing met, which are files but no regular ones.
class specialFiles {
public:
	void add(const struct stat& status);
	bool isEmpty() const { return countByKind.empty(); }
	// ", 2 named pipes, 1 socket" after a count of regular files, '' for none.
	std::string clause() const;

private:
	// "named pipe" => how many.
	orderedMap<std::string, long long> countByKind;
};
