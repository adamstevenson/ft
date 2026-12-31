#pragma once
#include "httpReport.h"
#include "json.h"

#include <string>
#include <vector>

// The same path fetched from two bases, A and B, and what differs: status, headers, size, time, and the first
// differing keys or lines of the bodies.
class httpComparison {
public:
	httpComparison(httpReport a, httpReport b) : a(std::move(a)), b(std::move(b)) {}

	void write() const;

private:
	// One compared field, as shown and as raw data on each side.
	struct field {
		std::string name;
		std::string shownA;
		std::string shownB;
		std::string rawA;
		std::string rawB;
	};

	// Every scalar and empty container of a JSON value, by its path: a.b, a[0].
	using jsonLeaves = orderedMap<std::string, std::string>;

	httpReport a;
	httpReport b;

	// The final url shows only after a redirect, and a header only when either side sent it. The size of an answer to
	// HEAD is the one announced.
	std::vector<field> fields() const;
	std::string sentence(const std::vector<field>& fields) const;
	static void writeField(const field& field);
	// What keeps a match or a difference from being taken at its word: a body that broke off, a certificate not
	// checked.
	void writeNotes() const;
	void writeBodies() const;
	static jsonLeaves leavesOf(const Json& value);
	static void writeKeyDifferences(const jsonLeaves& leavesA, const jsonLeaves& leavesB);
	static void writeLineDifferences(const Strings& linesA, const Strings& linesB);
};
