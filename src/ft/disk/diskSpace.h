#pragma once
#include <optional>
#include <string>

// The space of the filesystem a path is on, in bytes, as df(1) counts it.
struct diskSpace {
	long long size = 0;
	long long used = 0;
	// What an ordinary user can still write: the blocks reserved for root are neither used nor free.
	long long free = 0;

	// Nothing when it cannot be read, or the filesystem has no size.
	static std::optional<diskSpace> of(const std::string& path);

	// The share used of what an ordinary user can fill, rounded up; with more, once so many bytes more are used.
	long long percentUsed(long long more = 0) const;
};
