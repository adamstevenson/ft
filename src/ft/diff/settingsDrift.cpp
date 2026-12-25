#include "settingsDrift.h"

#include "files.h"
#include "ftReport.h"
#include "json.h"
#include "regex.h"
#include "shownPath.h"
#include "structuredDiff.h"
#include "toolMentions.h"

namespace {
	constexpr std::size_t SHOWN = 5;
	// A larger file is no hand-kept config, and parsing it on every read would cost more than the note is worth.
	constexpr long long MAX_BYTES = 65536;
	// The folders whose copy of a file the others are measured against.
	const std::string REFERENCE_FOLDER = "~^(?:baseline|base|defaults?|main|expected|reference|original|templates?)$~i";
	const std::string BARE_ARGUMENT = "~^[^\\s\"']+$~";

	bool isComparable(const std::string& path) {
		return settingsDrift::namesConfig(path) && files::isFile(path) && files::isReadable(path)
			&& files::size(path) <= MAX_BYTES;
	}

	// The earlier file of path's name to compare it with: the first in a baseline folder, else the first shown; ''
	// when there is none, or path is no config file to compare.
	std::string comparedFile(const std::string& path, const Strings& shownBefore) {
		if(!isComparable(path)) return "";
		const std::optional<std::string> real = files::resolved(path);
		std::string first;
		for(const std::string& other : shownBefore) {
			if(files::nameOf(other) != files::nameOf(path) || !isComparable(other) || files::resolved(other) == real) continue;
			if(regex::matches(REFERENCE_FOLDER, files::nameOf(files::folderOf(other)))) return other;
			if(first.empty()) first = other;
		}
		return first;
	}

	// A file whose text differs from the earlier one in layout only reads as changed to an eye laid over both.
	std::string sameWords(const std::string& earlier, bool hasSameBytes) {
		const std::string shown = shownPath::of(earlier) + " (shown earlier)";
		if(hasSameBytes) return "holds the same bytes as " + shown;
		return "holds the same settings as " + shown + ": only layout, quoting, comments or key order differ";
	}

	// A path as an ft_diff argument: bare, or quoted when it holds a space or a quote.
	std::string argumentFor(const std::string& path) {
		const std::string shown = shownPath::of(path);
		if(regex::matches(BARE_ARGUMENT, shown)) return shown;
		return Json(shown).plain();
	}
}

bool settingsDrift::namesConfig(const std::string& path) {
	return structuredDiff::readsByKey(files::nameOf(path));
}

void settingsDrift::writeNote(const std::string& path, const Strings& shownBefore) {
	const std::string earlier = comparedFile(path, shownBefore);
	if(earlier.empty()) return;
	const diffSide here = diffSide::ofFile(path);
	const diffSide there = diffSide::ofFile(earlier);
	const std::optional<structuredDiff> data = structuredDiff::of(here, there);
	if(!data) return;
	const std::string differences = data->settingWords(SHOWN);
	if(differences.empty()) {
		ftReport::note(sameWords(earlier, here.content() == there.content()));
		return;
	}
	ftReport::note("differs from " + shownPath::of(earlier) + " (shown earlier) in " + differences
		+ toolMentions::advice("; ft_diff file=" + argumentFor(path) + " against=" + argumentFor(earlier)
			+ " compares them key by key"));
}
