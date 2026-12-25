#include "diskSpace.h"

#include <cmath>
#include <sys/statvfs.h>

std::optional<diskSpace> diskSpace::of(const std::string& path) {
	struct statvfs blocks;
	if(::statvfs(path.c_str(), &blocks) != 0 || blocks.f_blocks == 0) return std::nullopt;
	diskSpace space;
	space.size = static_cast<long long>(blocks.f_blocks * blocks.f_frsize);
	space.used = static_cast<long long>((blocks.f_blocks - blocks.f_bfree) * blocks.f_frsize);
	space.free = static_cast<long long>(blocks.f_bavail * blocks.f_frsize);
	return space;
}

long long diskSpace::percentUsed(long long more) const {
	const long long usable = used + free;
	if(usable == 0) return 0;
	return static_cast<long long>(std::ceil(100.0 * static_cast<double>(used + more) / static_cast<double>(usable)));
}
