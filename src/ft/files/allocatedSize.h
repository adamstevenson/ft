#pragma once
#include <string>
#include <sys/stat.h>

// The space a file takes on disk beside its apparent size. They differ for a sparse file (a disk image,
// a database preallocated with holes), a compressed filesystem or a preallocated one; every small file
// also rounds up to a block, which says nothing. So the two are shown apart only when they differ by
// more than a block per file and by a factor of two or more.
class allocatedSize {
public:
	static long long of(const struct stat& status);
	// Whether this many files of apparent bytes in all, taking allocated on disk, differ by more than
	// each file's rounding up to a block.
	static bool differs(long long apparent, long long allocated, long long files);
	// Sparse: allocated well below the apparent size, so the space a copy or a full write needs is not
	// what the disk shows as used.
	static bool isSparse(long long apparent, long long allocated);
	// "  (sparse, 4KB on disk)" after a listed file that is sparse, '' for any other.
	static std::string sparseMark(const struct stat& status);
};
