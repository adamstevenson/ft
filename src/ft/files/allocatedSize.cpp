#include "allocatedSize.h"

#include "pathKind.h"
#include "wording.h"

#include <algorithm>
#include <cstdlib>

namespace {
	// st_blocks counts 512-byte units whatever the filesystem's block size.
	constexpr long long UNIT = 512;
	constexpr long long BLOCK = 4096;
	constexpr long long FACTOR = 2;
}

long long allocatedSize::of(const struct stat& status) {
	return static_cast<long long>(status.st_blocks) * UNIT;
}

bool allocatedSize::differs(long long apparent, long long allocated, long long files) {
	if(std::llabs(apparent - allocated) < BLOCK * std::max(1LL, files)) return false;
	return allocated * FACTOR <= apparent || apparent * FACTOR <= allocated;
}

bool allocatedSize::isSparse(long long apparent, long long allocated) {
	return allocated < apparent && differs(apparent, allocated, 1);
}

std::string allocatedSize::sparseMark(const struct stat& status) {
	const long long allocated = of(status);
	if(!pathKind::isFile(status) || !isSparse(static_cast<long long>(status.st_size), allocated)) return "";
	return "  (sparse, " + byteSize::label(allocated) + " on disk)";
}
