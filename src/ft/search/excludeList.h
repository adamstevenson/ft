#pragma once
#include "text.h"

#include <string>
#include <vector>

// The exclude entries of a search. An entry without a slash is a name glob, matched at any depth (a
// folder so named is not entered); one with a slash is a path glob, matched against the path as
// given, relative to the base and relative to each folder searched, so with paths=["media"] both
// media/.trash and .trash pass over media/.trash. A leading ./ and a trailing / are ignored. Measured:
// exclude="media/.trash" once matched no name, .trash was searched and a duplicate count came out
// wrong, so each entry remembers whether it matched and one that matched nothing is reported.
class excludeList {
public:
	explicit excludeList(const std::string& spec = "");

	bool isEmpty() const { return entries.empty(); }
	// The entries as given, comma-joined, as a sentence names them.
	std::string described() const;
	// A folder a search starts from, which a path entry is also read relative to.
	void searchFrom(const std::string& folder);
	// Whether an entry matches the path. Each entry that does is remembered, for unmatchedWords().
	bool excludes(const std::string& path);
	// The same for a path that a glob found, for which each folder on the way to it counts too, as a walk would not have
	// entered it: vendor in src/vendor/a.php for src/**/*.php, but not for src/vendor/*.php, which names that folder.
	bool excludesFound(const std::string& path, const std::string& glob);
	// "; exclude media/x matched nothing" for the entries that matched no path, '' when each matched one.
	std::string unmatchedWords() const;

private:
	struct entry {
		std::string given;
		bool isPath;
		// Brace lists expanded.
		Strings globs;
		bool hasMatched = false;
	};

	std::vector<entry> entries;
	// The folders a path entry is read relative to: the base, then each folder searched.
	Strings folders;

	bool matches(const entry& entry, const std::string& path) const;
};
