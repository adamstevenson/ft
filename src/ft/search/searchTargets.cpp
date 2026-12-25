#include "searchTargets.h"

#include "decodedFile.h"
#include "decodedStream.h"
#include "distinctPlaces.h"
#include "fail.h"
#include "fileProbe.h"
#include "files.h"
#include "ftReport.h"
#include "givenPath.h"
#include "legacyCharset.h"
#include "parallelWork.h"
#include "pathGlob.h"
#include "pathKind.h"
#include "regex.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "toolMentions.h"
#include "treeWalk.h"
#include "unreadableFolder.h"
#include "wording.h"

#include <algorithm>
#include <numeric>

namespace {
	// The fewest files worth a pass of the sieve: one that may hold a match is read again by the search.
	constexpr std::size_t FEWEST_SIEVED = 4;
	// How many bytes of text a byte of a compressed file is, about.
	constexpr long long TEXT_IN_COMPRESSED = 5;
	const std::string ENVIRONMENT = "~^/proc/(\\d+)/environ$~";

	std::string binaryWords(const std::string& path) {
		const std::optional<regex::match> environment = regex::first(ENVIRONMENT, path);
		if(!environment) return "binary";
		return "a process's environment"
			+ toolMentions::advice(": ft_env pid=" + (*environment)[1] + " pattern=... reads it");
	}

	// Why nothing can be read from the path: "a broken symlink", "a socket", "Permission denied"; '' for a readable file.
	std::string obstacleTo(const std::string& path) {
		const std::optional<struct stat> status = files::status(path);
		if(!status && files::isLink(path)) return "a broken symlink";
		if(status && !pathKind::isFile(*status)) return "a " + pathKind::word(*status);
		if(status && files::readPart(path, 0, 1)) return "";
		return files::lastProblem();
	}
}

searchTargets::searchTargets(const flagValues& flags)
	: isRecursive(flags.has("-r")), included(nameGlobList::included(flags.text("--include"))),
		excluded(flags.text("--exclude")) {}

void searchTargets::add(const std::string& path) {
	if(files::isFolder(path)) {
		if(!isRecursive) unaskedFolders.push_back(path);
		walk(givenPath::tidy(path));
		searched.wholeFolders.push_back(path);
		return;
	}
	if(!files::exists(path) && pathGlob::isPattern(path)) {
		addGlob(path);
		return;
	}
	searched.settled.push_back(path);
	found.push_back({path, origin::GIVEN});
}

// ft expands a glob itself because the MCP face hands it over with no shell, so one call covers tests/*.php less the
// file a grep -v would have dropped. A glob that names nothing is an error, as a missing path is.
void searchTargets::addGlob(const std::string& glob) {
	searched.addGlob(glob);
	for(const std::string& path : pathGlob::expandNoting(glob, globCaseMisses)) {
		searched.settled.push_back(path);
		if(excluded.excludesFound(path, glob)) continue;
		if(files::isFolder(path)) {
			if(isRecursive) walk(givenPath::tidy(path));
			continue;
		}
		consider(path, files::nameOf(path), origin::GLOB);
	}
}

void searchTargets::check(const fileSieve& sieve) {
	if(!unaskedFolders.empty()) {
		ftReport::reading("searched every file below " + briefList::ofPaths(unaskedFolders) + ", as recursive does");
	}
	lookAtTurnedAway();
	keepDistinct();
	const std::vector<firstLook> looks = looksAt(sieve);
	const std::size_t count = found.size();
	for(std::size_t index = 0; index < count; index++) {
		if(!looks[index].damage.empty()) unread[found[index].path] = looks[index].damage;
	}
	for(std::size_t index = 0; index < count; index++) {
		const auto& [path, from] = found[index];
		const firstLook& look = looks[index];
		if(!look.holdsText) continue;
		if(from != origin::WALK) named.push_back(path);
		if(!look.encoding) {
			if(from == origin::GIVEN) {
				checkGiven(path);
			} else {
				checkFound(path);
			}
			continue;
		}
		search(path, *look.encoding);
		if(!look.isSieved) continue;
		possible.back() = look.possible;
		unsieved.pop_back();
	}
	found.clear();
	measureRest();
	sieveRest(sieve);
}

// Walks alone never meet a file twice, so only a path given beside them, or found by a glob, can.
void searchTargets::keepDistinct() {
	if(searched.settled.empty()) return;
	const distinctPlaces places;
	std::unordered_map<std::string, std::size_t> positions;
	std::vector<foundFile> distinct;
	for(const foundFile& file : found) {
		std::string real = places.of(file.path);
		if(file.from != origin::WALK) real = places.reached(file.path);
		const auto [known, isNew] = positions.try_emplace(real, distinct.size());
		if(isNew) {
			distinct.push_back(file);
		} else {
			origin& from = distinct[known->second].from;
			from = std::min(from, file.from);
		}
	}
	found = std::move(distinct);
	std::erase_if(turnedAway, [&](const std::string& path) {
		return !positions.try_emplace(places.reached(path), found.size()).second;
	});
}

std::vector<searchTargets::firstLook> searchTargets::looksAt(const fileSieve& sieve) const {
	const std::size_t count = found.size();
	std::vector<firstLook> looks(count);
	parallelWork::each(count, static_cast<long long>(count) * parallelWork::FILE_COST_BYTES, [&](std::size_t index) {
		looks[index] = lookAt(found[index], sieve);
		return true;
	});
	passOverDamaged(looks);
	return looks;
}

// Read by the search itself, a damaged compressed file would end it.
void searchTargets::passOverDamaged(std::vector<firstLook>& looks) const {
	std::vector<std::size_t> packed;
	long long cost = 0;
	const std::size_t count = looks.size();
	for(std::size_t index = 0; index < count; index++) {
		if(!looks[index].isCompressed || !looks[index].holdsText) continue;
		packed.push_back(index);
		cost += files::size(found[index].path) * TEXT_IN_COMPRESSED;
	}
	parallelWork::each(packed.size(), cost, [&](std::size_t index) {
		firstLook& look = looks[packed[index]];
		look.damage = decodedFile::damageOf(found[packed[index]].path);
		look.holdsText = look.damage.empty();
		return true;
	});
}

// A file a walk or a glob found is searched when it holds text: plain, compressed or UTF-16/32. Binary files are passed
// over without a word, as grep -r does.
searchTargets::firstLook searchTargets::lookAt(const foundFile& file, const fileSieve& sieve) {
	firstLook look;
	if(file.from == origin::GIVEN) return look;
	std::string head;
	if(file.from == origin::WALK) {
		head = decodedFile::headOfRegular(file.path);
	} else {
		head = decodedFile::headOf(file.path);
	}
	look.holdsText = decodedFile::holdsText(file.path, head);
	look.isCompressed = !decodedFile::compressionIn(file.path, head).empty();
	if(!look.holdsText || (head.empty() && !files::isReadable(file.path))) return look;
	// A glob finds links too, which are searched by the name of their target, and what is no regular file.
	if(file.from == origin::GLOB && (head.empty() || files::isLink(file.path))) return look;
	look.encoding = decodedFile::encodingOf(file.path, head);
	if(!look.encoding->empty() || !decodedFile::isWhole(head)) return look;
	look.possible = sieve.possibleIn(head);
	look.isSieved = true;
	return look;
}

void searchTargets::search(const std::string& path, const std::string& encoding) {
	if(encoding.empty()) {
		unsieved.push_back(readable.size());
	} else {
		encodings[path] = encoding;
	}
	readable.push_back(path);
	possible.push_back(fileSieve::possiblePatterns::all());
}

// The rest are the plain files too large for their first bytes to be all of them, and those given by name.
void searchTargets::measureRest() {
	for(const std::size_t place : unsieved) {
		const long long size = decodedStream::sizeInStretches(readable[place]);
		if(size > 0) stretchedSizes[readable[place]] = size;
	}
}

void searchTargets::sieveRest(const fileSieve& sieve) {
	if(unsieved.size() < FEWEST_SIEVED || !sieve.readsStreams()) return;
	std::vector<long long> costs;
	for(const std::size_t place : unsieved) costs.push_back(files::size(readable[place]) + parallelWork::FILE_COST_BYTES);
	parallelWork::each(unsieved.size(), std::accumulate(costs.begin(), costs.end(), 0LL), [&](std::size_t index) {
		const std::size_t place = unsieved[index];
		if(const std::unique_ptr<byteStream> stream = byteStream::ofFile(readable[place])) {
			possible[place] = sieve.possibleIn(*stream);
		}
		return true;
	});
}

// A file read through a decoder (compressed, UTF-16/32) included. A binary file is skipped with that as the reason
// instead of failing the whole search.
void searchTargets::checkGiven(const std::string& path) {
	if(decodedFile::readsAsText(path)) {
		search(fileProbe::ofDecodedText(path).path(), decodedFile::encodingOf(path));
		return;
	}
	const std::string head = decodedFile::headOf(path);
	if(decodedFile::holdsText(path, head)) {
		search(fileProbe::probe(path).path(), decodedFile::encodingOf(path, head));
	} else {
		unread[path] = binaryWords(path);
	}
}

void searchTargets::checkFound(const std::string& path) {
	const std::string obstacle = obstacleTo(path);
	if(obstacle.empty()) {
		checkGiven(path);
	} else {
		unread[path] = obstacle;
	}
}

std::unique_ptr<byteStream> searchTargets::open(const std::string& path) const {
	if(encodings.find(path) != nullptr) return decodedFile::open(path);
	std::unique_ptr<byteStream> stream = byteStream::ofFile(path);
	if(!stream) fail("cannot read " + shownPath::of(path) + ": " + files::lastProblem());
	return stream;
}

long long searchTargets::sizeInStretches(const std::string& path) const {
	const auto known = stretchedSizes.find(path);
	if(known == stretchedSizes.end()) return 0;
	return known->second;
}

void searchTargets::walk(const std::string& folder) {
	excluded.searchFrom(folder);
	openFolders way;
	enter({folder, text::trimRight(files::resolved(folder).value_or(folder), "/")}, way);
	while(way.next()) {
		const auto& [name, kindBits] = way.entry();
		const std::string path = way.folder().path + "/" + name;
		if(text::isOneOf(name, skippedFolders::STATE) || excluded.excludes(path)) continue;
		const walkedEntry entry(path, kindBits);
		if(entry.isLink()) {
			if(files::isFolder(path) || included.admits(name)) skippedLinks.push_back(path);
		} else if(entry.isFolder()) {
			enter({path, way.folder().real + "/" + name}, way);
		} else if(entry.isFile()) {
			consider(path, name, origin::WALK);
		}
	}
}

void searchTargets::enter(const walkedFolder& folder, openFolders& way) {
	if(!walkedFolders.insert(folder.real).second) return;
	std::optional<std::vector<files::entry>> entries = files::entries(folder.path);
	if(entries && unreadableFolder::canEnter(folder.path)) {
		way.enter(folder, std::move(*entries));
	} else {
		closedFolders.push_back(folder.path);
	}
}

// One the include globs turn away only for its letter case is kept for the case note, others to be read for matches.
void searchTargets::consider(const std::string& path, const std::string& name, origin from) {
	if(included.admits(name)) {
		found.push_back({path, from});
		return;
	}
	const Strings pieces = included.piecesInAnyCase(name);
	if(pieces.empty() && turnedAway.size() >= MOST_LEFT_OUT) return;
	unseen.push_back({path, pieces});
	if(unseen.size() >= MOST_LEFT_OUT) lookAtTurnedAway();
}

void searchTargets::lookAtTurnedAway() {
	const std::size_t count = unseen.size();
	// Not a vector of bool, whose neighbours two threads cannot set at once.
	std::vector<char> areText(count, 0);
	parallelWork::each(count, static_cast<long long>(count) * parallelWork::FILE_COST_BYTES, [&](std::size_t index) {
		const std::string& path = unseen[index].path;
		if(decodedFile::holdsText(path)) areText[index] = 1;
		return true;
	});
	for(std::size_t index = 0; index < count; index++) {
		if(areText[index] == 0) continue;
		const auto& [path, pieces] = unseen[index];
		if(!pieces.empty()) {
			included.passOver(path, pieces);
		} else if(turnedAway.size() < MOST_LEFT_OUT) {
			turnedAway.push_back(path);
		}
	}
	unseen.clear();
}

std::string searchTargets::decodedWords() const {
	orderedMap<std::string, long long> byEncoding;
	for(const auto& [path, encoding] : encodings) byEncoding[encoding]++;
	Strings parts;
	for(const auto& [encoding, count] : byEncoding) {
		if(legacyCharset::isOne(encoding)) {
			parts.push_back(quantity::of(count, "file", "files") + " " + legacyCharset::howRead(encoding));
			continue;
		}
		std::string how = " decoded to UTF-8";
		if(decodedFile::isCompression(encoding)) how = " read decompressed";
		parts.push_back(quantity::of(count, encoding + " file", encoding + " files") + how);
	}
	if(parts.empty()) return "";
	return " (" + text::join(", ", parts) + ")";
}

std::string searchTargets::clauses() const {
	std::string words;
	if(!skippedLinks.empty()) {
		words += "; skipped " + quantity::readable(std::ssize(skippedLinks),
			"symbolic link", "symbolic links");
	}
	if(!unread.empty()) words += "; not searched: " + unreadListed();
	if(!closedFolders.empty()) words += "; could not read " + unreadableFolder::listed(closedFolders);
	return words + excluded.unmatchedWords() + included.caseMisses().clause(included.foldedSelector())
		+ globCaseMisses.clause(pathGlob::caseSelector(globCaseMisses));
}

void searchTargets::writeNotes() const {
	included.caseMisses().writeNote(included.foldedSelector());
	globCaseMisses.writeNote(pathGlob::caseSelector(globCaseMisses));
	if(!unread.empty()) ftReport::note("not searched: " + unreadListed());
	if(!closedFolders.empty()) ftReport::note("could not read " + unreadableFolder::listed(closedFolders));
	if(skippedLinks.empty()) return;
	ftReport::note("skipped " + quantity::readable(std::ssize(skippedLinks),
		"symbolic link", "symbolic links")
		+ ": "
		+ briefList::ofPaths(skippedLinks) + "; pass the target path to search it");
}

// "a.bin (binary), b.xz (does not decompress: corrupt, truncated, or over 256MB of text)".
std::string searchTargets::unreadListed() const {
	Strings parts;
	for(const auto& [path, reason] : unread) parts.push_back(shownPath::of(path) + " (" + reason + ")");
	return briefList::of(parts);
}
