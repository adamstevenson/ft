#include "numberedEnding.h"

#include "files.h"
#include "regex.h"

#include <algorithm>

namespace {
	// Fewer digits than a year has are a count or a version, which many unrelated names end in.
	constexpr long long LEAST_DIGITS = 4;
	constexpr std::size_t LEAST_ALIKE = 3;
	// Each file is tried as the odd one, against all the others.
	constexpr std::size_t MOST_TRIED = 50;

	// "invoice-2026-01-22.csv" as "invoice-9999-99-99.csv".
	std::string digitsAsNines(const std::string& path) {
		return regex::replace("~\\d~", "9", files::nameOf(path));
	}
}

std::string numberedEnding::of(const Strings& paths) {
	if(paths.size() < 2) return "";
	std::string ending = digitsAsNines(paths[0]);
	for(const std::string& path : paths) {
		const std::string name = digitsAsNines(path);
		const auto parting = std::mismatch(ending.rbegin(), ending.rend(), name.rbegin(), name.rend()).first;
		ending.erase(ending.begin(), parting.base());
	}
	ending = regex::replace("~^[^A-Za-z0-9]+~", "", ending);
	if(text::countOf(ending, "9") < LEAST_DIGITS) return "";
	return ending;
}

std::string numberedEnding::oddOneOf(const Strings& paths) {
	const std::size_t count = paths.size();
	if(count <= LEAST_ALIKE || count > MOST_TRIED || !of(paths).empty()) return "";
	for(std::size_t index = 0; index < count; index++) {
		if(text::countOf(digitsAsNines(paths[index]), "9") < LEAST_DIGITS) continue;
		Strings others = paths;
		others.erase(others.begin() + static_cast<std::ptrdiff_t>(index));
		if(!of(others).empty()) return paths[index];
	}
	return "";
}

bool numberedEnding::isOn(const std::string& path, const std::string& ending) {
	return text::endsWith(digitsAsNines(path), ending);
}
