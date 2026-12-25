#pragma once
#include <string>

// What a copy or move carries, for the line that reports it.
class transferTally {
public:
	void countFile(long long size);
	void countLink() { links++; }
	void countFolder() { folders++; }
	void add(const transferTally& other);
	// "2 files, 1 link, 2 folders, 15 bytes": links and folders only when there are some.
	std::string label() const;

private:
	long long files = 0;
	long long links = 0;
	long long folders = 0;
	long long bytes = 0;
};
