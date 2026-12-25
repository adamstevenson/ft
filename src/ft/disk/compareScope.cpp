#include "compareScope.h"

#include "files.h"
#include "hashInputs.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "wording.h"

#include <algorithm>
#include <limits>

namespace {
	// The files left out of a comparison are counted up to this many: the exact number takes a walk of the whole folder
	// and tells a reader nothing more.
	constexpr long long MOST_COUNTED = 500;

	// The files ft hash would read under these paths with only the flags that keep a file out on purpose; one more than
	// most when there are more.
	long long fileCount(const Strings& paths, const flagValues& flags,
			long long most = std::numeric_limits<long long>::max()) {
		const flagValues deliberate = flags.only({"--exclude", "--all", "--follow"});
		fileSelection selection = fileSelection::shared(deliberate, skippedFolders::BULKY);
		hashInputs inputs(deliberate.has("--follow"), selection);
		inputs.stopPast(static_cast<std::size_t>(most));
		inputs.gather(paths);
		return static_cast<long long>(inputs.files().size());
	}

	// The deepest folder holding every path given, '' when a path does not exist.
	std::string sharedFolder(const Strings& given) {
		Strings shared;
		for(std::size_t index = 0; index < given.size(); index++) {
			const std::optional<std::string> real = files::resolved(given[index]);
			if(!real) return "";
			const Strings segments = text::split("/", files::folderOf(*real));
			if(index == 0) shared = segments;
			const auto parted = std::mismatch(shared.begin(), shared.end(), segments.begin(), segments.end()).first;
			shared.erase(parted, shared.end());
		}
		return text::join("/", shared);
	}

	std::string filteredWords(const Strings& given, long long compared, const fileSelection& selection,
			const flagValues& flags) {
		if(!selection.narrows()) return "";
		const long long total = fileCount(given, flags);
		if(total <= compared) return "";
		const std::string all = std::to_string(total);
		return selection.described() + " picked " + std::to_string(compared) + " of the " + all + " files under "
			+ briefList::ofPaths(given)
			+ "; a copy under another name was not compared: drop the filter to compare all " + all;
	}
}

std::string compareScope::note(const Strings& given, long long compared, const fileSelection& selection,
		const flagValues& flags) {
	const bool hasFolder = std::any_of(given.begin(), given.end(), files::isFolder);
	if(hasFolder) return filteredWords(given, compared, selection, flags);
	const std::string folder = sharedFolder(given);
	if(folder.empty() || folder == "/") return "";
	const long long others = fileCount({folder}, flags, compared + MOST_COUNTED) - compared;
	if(others <= 0) return "";
	std::string left = quantity::of(others, "more file", "more files");
	std::string all = " " + std::to_string(compared + others);
	if(others > MOST_COUNTED) {
		left = "over " + std::to_string(MOST_COUNTED) + " more files";
		all = "";
	}
	std::string verb = " were";
	if(others == 1) verb = " was";
	return "only the " + quantity::of(compared, "file given was", "files given were") + " compared; " + left + " under "
		+ shownPath::of(folder) + verb + " not, so a copy under another name would be missed: "
		"give the folder to compare all"
		+ all;
}
