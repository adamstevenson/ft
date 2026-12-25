#pragma once
#include "archiveNesting.h"

// ft archive read: one file member's text, numbered, without extracting anything.
class archiveMemberRead {
public:
	static constexpr long long DEFAULT_LINES = 2000;

	// The exit code. The nesting names a file, or holds only one.
	static int report(const archiveNesting& nesting, long long lines);
};

// ft archive list: what an archive holds, then each entry.
class archiveListing {
public:
	// The exit code.
	static int report(const archiveNesting& nesting, long long limit);
	// For a read that named an archive and no file in it: the listing, and how a file in it is named.
	static int reportForRead(const archiveNesting& nesting, long long limit);
};
