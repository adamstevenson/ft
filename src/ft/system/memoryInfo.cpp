#include "memoryInfo.h"

#include "files.h"
#include "numbers.h"
#include "text.h"
#include "wording.h"

namespace {
	constexpr double OOM_SHARE = 0.05;

	std::string record(const std::string& name, long long bytes) {
		return name + "\t" + std::to_string(bytes) + "\n";
	}
}

memoryInfo memoryInfo::read() {
	memoryInfo memory;
	for(const std::string& line : text::split("\n", files::read("/proc/meminfo").value_or(""))) {
		const Strings parts = text::split(":", line, 2);
		if(parts.size() < 2) continue;
		const long long bytes = text::toInteger(parts[1]) * 1024;
		if(parts[0] == "MemTotal") memory.total = bytes;
		if(parts[0] == "MemAvailable") memory.available = bytes;
		if(parts[0] == "SwapTotal") memory.swapTotal = bytes;
		if(parts[0] == "SwapFree") memory.swapFree = bytes;
	}
	return memory;
}

std::string memoryInfo::sentence() const {
	double share = 0;
	if(total > 0) share = 100 * static_cast<double>(available) / static_cast<double>(total);
	return "memory: " + byteSize::label(available) + " of " + byteSize::label(total) + " available ("
		+ numbers::roundedText(share, 0)
		+ "%); swap " + byteSize::label(swapTotal - swapFree) + " of " + byteSize::label(swapTotal) + " used.";
}

bool memoryInfo::isNearOom() const {
	return total > 0 && static_cast<double>(available) < static_cast<double>(total) * OOM_SHARE;
}

std::string memoryInfo::records() const {
	return record("memory_total", total) + record("memory_available", available) + record("swap_total", swapTotal)
		+ record("swap_used", swapTotal - swapFree);
}
