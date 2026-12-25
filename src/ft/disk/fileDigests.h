#pragma once
#include <string>
#include <vector>

// A file to hash. The texts it names must live until the digests are made.
struct digestJob {
	const std::string& path;
	const std::string& algorithm;
	// Its bytes, which decide how many threads the work is worth.
	long long size;
};

struct fileDigest {
	// '' when the file was not read, with the reason in problem when it could not be.
	std::string hex;
	std::string problem;
};

// The digests of many files, in the order of the jobs, by as many threads as the bytes are worth.
class fileDigests {
public:
	static std::vector<fileDigest> of(const std::vector<digestJob>& jobs);
};
