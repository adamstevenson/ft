#pragma once
#include "lineBlock.h"
#include "lineFilter.h"
#include "text.h"

#include <string>
#include <unordered_set>
#include <vector>

class searchTargets;

// ft grep --multiline: a pattern that may span lines runs over each file whole, ^ and $ at every line,
// and each match prints the lines it covers, the first as file:N: and the rest as file-N-, the way
// context lines print; N: and N- alone when one file is searched. An empty match, as ^$ finds, prints its line.
class spanningMatches {
public:
	// clip: the bytes kept either side of a match, 0 for whole lines.
	spanningMatches(const searchTargets& targets, long long limit, long long clip)
		: targets(targets), limit(limit), clip(clip) {}

	// Answers the search: bares are the patterns as given, sources the PCRE to run for each.
	int report(const Strings& bares, const Strings& sources, const std::string& modifiers);

private:
	const searchTargets& targets;
	long long limit;
	long long clip;
	long long total = 0;
	// The files PCRE gave up on (patternLimit).
	long long unchecked = 0;
	// Whether a match past the limit was found.
	bool isCut = false;
	std::unordered_set<std::string> matchedFiles;

	void printIn(const std::string& path, const std::string& pattern);
};

// ft grep --block: every match expanded to its enclosing block, blocks deduped so several matches in one
// block print it once. Each line that matches keeps the ':' separator; the others use '-', as grep -C does.
// where and where_not judge a block by its whole text: where_not finds the one block that lacks something.
class enclosingBlocks {
public:
	// The filter's ^ and $ are to match at every line of a block. clip is as for spanningMatches.
	enclosingBlocks(const searchTargets& targets, long long limit, long long clip, const lineFilter& filter)
		: targets(targets), limit(limit), clip(clip), filter(filter) {}

	// Prints the blocks around the lines any of the delimited patterns matches, until the limit is reached.
	void print(const Strings& patterns);
	long long count() const { return printed; }
	// The blocks found that the filter did not keep.
	long long droppedCount() const { return dropped; }
	// The lines PCRE gave up on (patternLimit), and the blocks it gave up on when the filter judged them.
	long long uncheckedLines() const { return unchecked; }
	long long uncheckedBlocks() const { return unjudged; }
	void writeVerdict(const std::string& patternsCounted) const;
	// What the blocks printed leave out.
	void writeNotes() const;

private:
	// For each line the first pattern that matches it, null for none.
	using lineMatches = std::vector<const std::string*>;

	const searchTargets& targets;
	long long limit;
	long long clip;
	lineFilter filter;
	long long printed = 0;
	long long dropped = 0;
	long long unchecked = 0;
	long long unjudged = 0;
	// Whether a block past the limit was found.
	bool isCut = false;

	void printIn(const std::string& path, const Strings& patterns);
	lineMatches matchesIn(const lineViews& lines, const Strings& patterns);
	bool keeps(const lineViews& lines, const lineBlock& block);
	void printBlock(const std::string& path, const lineViews& lines, const lineBlock& block,
		const lineMatches& matches) const;
};
