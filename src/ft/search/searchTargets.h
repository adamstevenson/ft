#pragma once
#include "argParser.h"
#include "byteStream.h"
#include "caseMisses.h"
#include "descent.h"
#include "excludeList.h"
#include "fileSieve.h"
#include "files.h"
#include "nameGlobList.h"
#include "orderedMap.h"
#include "searchedArea.h"
#include "text.h"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The files a grep searches: those the call names, itself or by a glob, and those a folder walk finds, less what
// include, exclude and the binary check turn away, with the words that say what was not searched.
class searchTargets {
public:
	// The most files turned away by include that are kept to be read for matches.
	static constexpr std::size_t MOST_LEFT_OUT = 2000;

	explicit searchTargets(const flagValues& flags);

	// A folder is walked, and without recursive a note says so. An exact path is always searched, and one that is
	// missing or cannot be read fails the whole search, as a mistyped path should; one that a walk or a glob found is
	// named as not searched. The walk skips .git, .claude, symlinks and binary files, and both the walk and a glob
	// honour include and exclude. A file that several paths reach is searched once, under its first name.
	void add(const std::string& path);
	// Once every path is added: tells the files that can be read as text from those that cannot, and has the sieve look
	// at the text of each.
	void check(const fileSieve& sieve);

	// The files to search, a link given resolved.
	const Strings& paths() const { return readable; }
	// Whether the file, by its place in paths(), may hold a line for this pattern of the sieve.
	bool mayHold(std::size_t file, std::size_t pattern) const { return possible[file].has(pattern); }
	// For a search with other patterns than the sieve's.
	void forgetSieve() { possible.assign(readable.size(), fileSieve::possiblePatterns::all()); }
	// The text of one of them.
	std::unique_ptr<byteStream> open(const std::string& path) const;
	// decodedStream::sizeInStretches() of one of them.
	long long sizeInStretches(const std::string& path) const;
	// The files the call named, itself or by a glob, not those a walk found.
	const Strings& namedFiles() const { return named; }
	// What the walks and the ** globs took in, for the look around it.
	const searchedArea& area() const { return searched; }
	// The walked text files the include globs turned away.
	const Strings& leftOut() const { return turnedAway; }
	Strings skippedFiles() const { return unread.keys(); }
	nameGlobList& includes() { return included; }
	excludeList& excludes() { return excluded; }

	// " (1 gzip-compressed file read decompressed, 1 UTF-16LE file decoded to UTF-8)" after the counts,
	// '' when every file was read as its bytes.
	std::string decodedWords() const;
	std::string unmatchedWords() const { return excluded.unmatchedWords(); }
	// What was not searched, as clauses of a sentence that found nothing: "; skipped 3 symbolic links",
	// "; not searched: bin.dat (binary)", "; could not read keys/ (...)", then the exclude entries and the files passed
	// over by case.
	std::string clauses() const;
	// The same as notes after a verdict, less the exclude entries, which unmatchedWords() names in it.
	void writeNotes() const;

private:
	// Of a file reached in two ways the first of these counts.
	enum class origin { GIVEN, GLOB, WALK };

	struct foundFile {
		std::string path;
		origin from;
	};

	// A file whose name the include globs turned away, with those that take it in another letter case.
	struct turnedAwayFile {
		std::string path;
		Strings pieces;
	};

	// What a file's first bytes tell, and of a compressed file whether all of it decompresses.
	struct firstLook {
		bool holdsText = true;
		// Why a compressed file cannot be read, '' for any other.
		std::string damage;
		// Unset for a file that is to be checked by its path, so that its problem is told.
		std::optional<std::string> encoding;
		fileSieve::possiblePatterns possible = fileSieve::possiblePatterns::all();
		bool isSieved = false;
		bool isCompressed = false;
	};

	struct walkedFolder {
		std::string path;
		// The same with every symlink followed.
		std::string real;
	};
	using openFolders = descent<walkedFolder, files::entry>;

	bool isRecursive;
	nameGlobList included;
	excludeList excluded;
	caseMisses globCaseMisses;
	// The folders given without recursive.
	Strings unaskedFolders;
	std::vector<foundFile> found;
	// Turned away and not yet looked at.
	std::vector<turnedAwayFile> unseen;
	Strings readable;
	// Beside each readable file, what may be found in it.
	std::vector<fileSieve::possiblePatterns> possible;
	// The places of the readable files the sieve has not looked at.
	std::vector<std::size_t> unsieved;
	// The size of each file to search that is large enough to be read in stretches.
	std::unordered_map<std::string, long long> stretchedSizes;
	// The encoding of each file to search that is read through a decoder.
	orderedMap<std::string, std::string> encodings;
	Strings named;
	searchedArea searched;
	Strings turnedAway;
	// Symlinks a walk passed over: never followed, since one can loop or lead out of the tree.
	Strings skippedLinks;
	// The real paths of the folders walked.
	std::unordered_set<std::string> walkedFolders;
	// Folders a walk could not look into.
	Strings closedFolders;
	// Files not searched, with the reason: binary in an explicit list, damaged where it is compressed, or found by a walk
	// or a glob and not to be read.
	orderedMap<std::string, std::string> unread;

	void addGlob(const std::string& glob);
	void walk(const std::string& folder);
	// A folder walked before is passed over.
	void enter(const walkedFolder& folder, openFolders& way);
	void consider(const std::string& path, const std::string& name, origin from);
	void lookAtTurnedAway();
	void keepDistinct();
	std::vector<firstLook> looksAt(const fileSieve& sieve) const;
	static firstLook lookAt(const foundFile& file, const fileSieve& sieve);
	void passOverDamaged(std::vector<firstLook>& looks) const;
	void checkGiven(const std::string& path);
	void checkFound(const std::string& path);
	void search(const std::string& path, const std::string& encoding);
	void measureRest();
	void sieveRest(const fileSieve& sieve);
	std::string unreadListed() const;
};
