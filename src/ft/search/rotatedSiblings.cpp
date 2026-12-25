#include "rotatedSiblings.h"

#include "compression.h"
#include "decodedStream.h"
#include "distinctPlaces.h"
#include "files.h"
#include "fileStretch.h"
#include "lineFilter.h"
#include "lineScan.h"
#include "logLevels.h"
#include "parallelWork.h"
#include "regex.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <atomic>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace {
	// What logrotate adds to a log's name: a number or a date, then perhaps a compression suffix.
	const std::string ROTATED = std::string("~^(.+?)(?:\\.\\d+|-\\d{8})") + compression::SUFFIX_PATTERN + "?$~";
	const std::string COMPRESSED = std::string("~") + compression::SUFFIX_PATTERN + "$~";
	constexpr std::size_t SHOWN = 4;

	// app.log for app.log.2.gz, app.log-20261128 and app.log itself.
	std::string stemOf(const std::string& name) {
		const std::optional<regex::match> found = regex::first(ROTATED, name);
		if(found) return (*found)[1];
		return name;
	}

	bool isRotation(const std::string& path) {
		const std::string name = files::nameOf(path);
		return stemOf(name) != name;
	}

	// The names of the rotations of each log, by the name of the log.
	using rotationNames = std::unordered_map<std::string, Strings>;

	rotationNames rotationsAmong(const Strings& names) {
		rotationNames rotations;
		for(const std::string& name : names) {
			const std::string stem = stemOf(name);
			if(stem != name) rotations[stem].push_back(name);
		}
		return rotations;
	}

	// Those in a folder, which is read once however many of its files a call names.
	const rotationNames& rotationsIn(const std::string& folder) {
		static std::unordered_map<std::string, rotationNames> listings;
		const auto known = listings.find(folder);
		if(known != listings.end()) return known->second;
		return listings.emplace(folder, rotationsAmong(files::names(folder).value_or(Strings()))).first->second;
	}

	// The rotations among the paths, resolved. A file of any other name is one only when it links to it.
	std::unordered_set<std::string> rotationsSearched(const Strings& searched, const distinctPlaces& places) {
		std::unordered_set<std::string> rotations;
		for(const std::string& path : searched) {
			if(isRotation(path) || files::isLink(path)) rotations.insert(places.reached(path));
		}
		return rotations;
	}

	// The rotations of the log that were not searched, in their natural order.
	Strings unlisted(const std::string& folder, const std::string& stem, Strings rotations,
		const std::unordered_set<std::string>& searched) {
		if(!files::isFile(folder + "/" + stem) && regex::kept(COMPRESSED, rotations).empty()) return {};
		std::stable_sort(rotations.begin(), rotations.end(), [](const std::string& left, const std::string& right) {
			return text::compareNaturally(left, right) < 0;
		});
		Strings left;
		for(const std::string& name : rotations) {
			const std::string path = folder + "/" + name;
			if(!searched.contains(path) && files::isFile(path)) left.push_back(path);
		}
		return left;
	}

	// Whether a rotation is named by its date, app.log-20261127, and not by its number, app.log.2.
	bool isDated(const std::string& path) {
		const std::string name = files::nameOf(path);
		const std::string stem = stemOf(name);
		return name != stem && name[stem.size()] == '-';
	}

	// Whether the names of a log's rotations tell which is older. A number and a date cannot be compared.
	bool areInOneSequence(const Strings& rotations) {
		const auto dated = std::count_if(rotations.begin(), rotations.end(), isDated);
		return dated == 0 || dated == std::ssize(rotations);
	}

	// Of two rotations in one sequence: app.log.2 is older than app.log.1, and app.log-20261127 than app.log-20261128.
	bool isOlder(const std::string& left, const std::string& right) {
		const int order = text::compareNaturally(files::nameOf(left), files::nameOf(right));
		if(isDated(left)) return order < 0;
		return order > 0;
	}

	// "logs/app.log.1:5 at 2026-12-01T03:23:39Z", '' for a file without an ERROR entry.
	std::string firstErrorIn(const std::string& path) {
		if(!files::isReadable(path)) return "";
		const std::unique_ptr<byteStream> stream = decodedStream::open(path);
		lineScan lines(*stream, "");
		std::string_view line;
		while(lines.next(line)) {
			if(!logLevels::isStampedEntry(line) || logLevels::of(line) != "ERROR") continue;
			return shownPath::of(path) + ":" + std::to_string(lines.number()) + " at " + logLevels::timestampOf(line);
		}
		return "";
	}
}

std::string rotatedSiblings::earliestErrorWords(const std::string& log, const Strings& alsoRead) {
	const std::string stem = files::folderOf(log) + "/" + stemOf(files::nameOf(log));
	Strings read = {log};
	for(const std::string& path : alsoRead) {
		if(files::folderOf(path) + "/" + stemOf(files::nameOf(path)) != stem) continue;
		if(!text::isOneOf(path, read)) read.push_back(path);
	}
	if(read.size() < 2) return "";
	const auto rotationsEnd = std::partition(read.begin(), read.end(), isRotation);
	if(!areInOneSequence(Strings(read.begin(), rotationsEnd))) return "";
	// The log itself stays the last, as the newest.
	std::sort(read.begin(), rotationsEnd, isOlder);
	Strings names;
	for(const std::string& path : read) names.push_back(files::nameOf(path));
	for(const std::string& path : read) {
		const std::string found = firstErrorIn(path);
		if(found.empty()) continue;
		return "oldest first: " + briefList::of(names) + "; the earliest ERROR in these " + std::to_string(read.size())
			+ " files is " + found;
	}
	return "";
}

std::vector<rotatedSiblings> rotatedSiblings::leftOut(const Strings& named, const Strings& searched) {
	const distinctPlaces places;
	// Looked for only once a log has rotations, as few have.
	std::optional<std::unordered_set<std::string>> searchedReal;
	std::vector<rotatedSiblings> logs;
	std::unordered_set<std::string> seen;
	for(const std::string& path : named) {
		const std::string real = places.reached(path);
		const std::string folder = files::folderOf(real);
		const std::string stem = stemOf(files::nameOf(real));
		const rotationNames& rotations = rotationsIn(folder);
		const auto ofLog = rotations.find(stem);
		if(ofLog == rotations.end() || !files::isFile(real)) continue;
		if(!seen.insert(folder + "/" + stem).second) continue;
		if(!searchedReal) searchedReal = rotationsSearched(searched, places);
		const Strings left = unlisted(folder, stem, ofLog->second, *searchedReal);
		if(!left.empty()) logs.push_back(rotatedSiblings(files::folderOf(path), stem, left));
	}
	return logs;
}

Strings rotatedSiblings::searchWordsFor(const Strings& named, const Strings& searched, const std::string& tool,
	const lineQuery& query, long long found) {
	Strings words;
	for(const rotatedSiblings& log : leftOut(named, searched)) {
		const long long matching = matchingLines(log.paths, query);
		if(matching > 0) words.push_back(log.searchWords(tool, matching, found));
	}
	return words;
}

long long rotatedSiblings::matchingLines(const Strings& paths, const lineQuery& query) {
	// Several threads add to it.
	std::atomic<long long> count = 0;
	const auto countLine = [&](long long, std::string_view line) {
		if(!text::trimmed(line, " \t\v\f\r").empty() && query.filter.keeps(line)) count++;
	};
	Strings unstretched;
	long long cost = 0;
	for(const std::string& path : paths) {
		if(!files::isReadable(path)) continue;
		if(const long long size = decodedStream::sizeInStretches(path)) {
			fileStretch::each(path, size,
				[&](std::size_t, const std::string& text) { query.matcher.each(text, countLine); }, [](std::size_t) {});
			continue;
		}
		unstretched.push_back(path);
		cost += files::size(path) + parallelWork::FILE_COST_BYTES;
	}
	parallelWork::each(unstretched.size(), cost, [&](std::size_t index) {
		query.matcher.each(*decodedStream::open(unstretched[index]), countLine);
		return true;
	});
	return count;
}

std::string rotatedSiblings::searchWords(const std::string& tool, long long matching, long long found) const {
	std::string readsCompressed;
	if(!compressedSuffix().empty()) readsCompressed = tool + " reads " + compressedSuffix() + ", so ";
	std::string counted = quantity::of(matching, "more matching line", "more matching lines");
	if(found > 0) {
		counted += ", " + std::to_string(found + matching) + " with the " + std::to_string(found) + " found here";
	}
	return heldWords() + " not searched (" + counted + "); " + readsCompressed + "name them or pass " + glob();
}

std::string rotatedSiblings::shownWords() const {
	std::string hint = "name them to read them";
	if(!compressedSuffix().empty()) hint = "ft_show reads " + compressedSuffix() + ", so name them";
	return heldWords() + " not shown; " + hint;
}

// "logs/gateway/ also holds app.log.2.gz, app.log.3.gz, older rotations of app.log"
std::string rotatedSiblings::heldWords() const {
	Strings names;
	for(const std::string& path : paths) names.push_back(files::nameOf(path));
	return shownPath::marked(folder) + " also holds " + briefList::of(names, SHOWN) + ", older rotations of " + stem;
}

// logs/gateway/app.log*, the glob that names the log and every rotation of it.
std::string rotatedSiblings::glob() const {
	std::string shown = shownPath::marked(folder);
	if(shown == "./") shown = "";
	return shown + stem + "*";
}

std::string rotatedSiblings::compressedSuffix() const {
	for(const std::string& path : paths) {
		const std::string format = compression::formatNamed(path);
		if(!format.empty()) return compression::suffixFor(format);
	}
	return "";
}
