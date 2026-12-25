#pragma once
#include "diffSide.h"
#include "text.h"

#include <optional>
#include <string>
#include <vector>

// Two files that parse as the same format (JSON, or INI, YAML or .env by name) compared as data first: a reindent or
// a reordering of keys is no change, and a real change is named by its leaf path, "db.port: 5432 -> 5433". Objects
// give dotted keys, and an INI file "[section] key"; an array's items are leaves of their own, written path[i], so an
// item added to a list reads as one more leaf (and those after it, when it went in the middle).
class structuredDiff {
public:
	struct leaf {
		std::string path;
		// As JSON, or as envSettings writes it.
		std::string value;
	};

	// Nothing unless both sides parse as one format.
	static std::optional<structuredDiff> of(const diffSide& left, const diffSide& right);
	// Whether ft diff compares files named as path is by key.
	static bool readsByKey(const std::string& path);

	// "1 setting: cache.ttl 300 vs 600", the first most differences in key order, the left side's value before the
	// right's; '' when the data are the same.
	std::string settingWords(std::size_t most) const;
	// Whether the leaves report() lists say all that a text diff of lineCount changed lines would, which is then
	// mostly formatting and reordering.
	bool standsFor(long long lineCount) const;
	// The verdict, then each changed leaf and each that only one side holds, as a label. left and right as given to of().
	// A leaf of one side is said to be only in that file: "added" and "removed" read either way. Measured: Sonnet 5
	// compared v2 against v1 and reported the setting v2 had dropped as added.
	void report(const diffSide& left, const diffSide& right, const std::string& places) const;

private:
	struct change {
		std::string path;
		std::string left;
		std::string right;
	};

	std::string format;
	// Each in the order of the paths.
	std::vector<change> changed;
	std::vector<leaf> onlyInLeft;
	std::vector<leaf> onlyInRight;
	// Whether the files differ in nothing the leaves do not hold, formatting and order apart.
	bool leavesHoldAll = true;

	structuredDiff(const std::string& format, std::vector<leaf> left, std::vector<leaf> right);
	static std::optional<structuredDiff> ofJson(const diffSide& left, const diffSide& right);
	// Of two files whose names tell one other format.
	static std::optional<structuredDiff> ofNamed(const diffSide& left, const diffSide& right);
	std::size_t differenceCount() const { return changed.size() + onlyInLeft.size() + onlyInRight.size(); }
	bool showsEveryLeaf() const;
	// What two files of the same data may still differ in.
	std::string formDifferences() const;
	// The lines report() lists, the names of the files as it gives them.
	Strings leafLines(const std::string& inLeft, const std::string& inRight) const;
	std::string valueWords(const std::string& encoded) const;
};
