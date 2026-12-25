#pragma once
#include "orderedMap.h"
#include "text.h"

#include <string>
#include <string_view>
#include <vector>

// Where a line is: "logs/a.log:12", or its number alone for lines counted across inputs (source '').
struct linePlace {
	std::string_view source;
	long long number;

	// The source a row of a search names: '' when the search reads one file, since its verdict names that.
	static std::string sourceAmong(const Strings& paths, const std::string& path);
	std::string text() const;
	// What a row starts with: "logs/a.log:12:" for a match, "logs/a.log-12-" for a line around it.
	std::string lead(const std::string& separator) const;
};

// A place that outlives the search of its file.
struct keptPlace {
	std::string source;
	long long number = 0;

	keptPlace() = default;
	explicit keptPlace(const linePlace& place) : source(place.source), number(place.number) {}

	std::string text() const { return linePlace{source, number}.text(); }
	// The place of a line counted among those that so many others come before.
	keptPlace after(long long linesBefore) const;
};

// The durations written right after one literal (took 1980ms, took 2.15s), each converted to milliseconds, so a
// search that took the lines in one unit can be told which value is the largest and smallest across all of them.
// Measured: five runs answered the slowest request from the ms lines alone, passing over a 2.15s among the s lines.
class durationsAfter {
public:
	explicit durationsAfter(const std::string& literal = "") : literal(literal) {}

	// The text after the literal on one line, and where that line is.
	void add(std::string_view after, const linePlace& place);
	// As literalMisses::join() does.
	void join(const durationsAfter& later, long long linesBefore);
	// "; the duration after "took" is written in 2 units (ms, s): in ms the largest is 2150 (2.15s, payments.log:5)
	// and the smallest 61 (61ms, payments.log:40)", '' when every one is in the same unit.
	std::string words() const;

private:
	struct amount {
		double milliseconds = 0;
		std::string written;
		keptPlace place;
	};

	std::string literal;
	orderedMap<std::string, bool> units;
	amount largest;
	amount smallest;
	// The groups of the last duration read, kept so that a line costs no memory of its own.
	std::vector<std::string_view> groups;

	// Makes it the largest and the smallest where it is; the first of equal ones stays.
	void compare(const amount& candidate, bool isFirst);
	static std::string described(const amount& amount);
};

// Lines that hold the longest literal of a pattern but fail the whole pattern. Measured: took (\d+)ms matched
// 78 of 154 payment lines and passed over 76 written "took 0.47s", the slowest request among them.
class literalMisses {
public:
	// The pattern as given; '' for a search no hint reads (a fixed or inverted one, several patterns at once).
	literalMisses(const std::string& pattern, const std::string& modifiers);

	// Watches for the name in the literal as a whole word: load for load\(, whose bracket is why a line that names
	// it is missed.
	void narrowToName();
	// What the lines watched for hold and so does every line with the needle; '' when no such text is known.
	std::string sharedWith(const std::string& needle) const;

	bool watches() const { return !literal.empty(); }
	// Whether every line these look at holds the needle.
	bool isOnLinesWith(const std::string& needle) const {
		return !watches() || (!foldCase && text::contains(literal, needle));
	}
	bool holdsLiteral(std::string_view line) const { return position(line) != text::npos; }

	// Any line that holds the literal, matched or not: the duration written after it, for the units words.
	void observe(std::string_view line, const linePlace& place);
	// A line the pattern missed that holds its literal.
	void add(std::string_view line, const linePlace& place);
	// Takes in what was seen of the lines after these, which were counted from the first of them on: linesBefore is how
	// many come before that one.
	void join(const literalMisses& later, long long linesBefore);
	// Where the first line added is, as linePlace::text() gives it; '' for none.
	std::string exampleKey() const;

	// Whether the near misses are enough, in number and beside the matching lines, to change an answer.
	bool matters(long long matched) const;
	// "76 more lines hold "took " but not the whole pattern, e.g. payments.log:2 "… took 0.47s"; widen the
	// pattern to take them", where naming the first; '' when they do not matter.
	std::string words(long long matched, const std::string& where) const;
	// The words as a clause of a sentence that found nothing.
	std::string clause(const std::string& where) const;
	// "3 more lines hold "load" but not load\(, e.g. src/tasks.php:4 "..."" for the literal of one side of a |, after
	// so many matching lines that hold it; '' when there are none, or so many that the side asks for one of them.
	std::string sideWords(const std::string& side, long long matched) const;

private:
	std::string literal;
	bool foldCase = false;
	bool isWholeWord = false;
	long long count = 0;
	std::string example;
	keptPlace examplePlace;
	durationsAfter durations;

	// Where the line holds the literal, text::npos for nowhere.
	std::size_t position(std::string_view line) const;
	std::size_t positionFrom(std::string_view line, std::size_t start) const;
};
