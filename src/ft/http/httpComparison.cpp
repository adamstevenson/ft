#include "httpComparison.h"

#include "exactNumbers.h"
#include "ftReport.h"
#include "leafWalk.h"
#include "urlParts.h"
#include "wording.h"

#include <algorithm>

namespace {
	const Strings COMPARED_HEADERS = {"location", "cache-control", "server"};
	constexpr std::size_t SHOWN_LINES = 4;
	constexpr std::size_t SHOWN_KEYS = 15;
	constexpr std::size_t LINE_CLIP = 160;
	constexpr std::size_t HEADING_WIDTH = 14;

	std::string orNone(const std::string& value) {
		if(value.empty()) return "(none)";
		return value;
	}

	std::string bodySize(const httpReport& report) {
		return byteSize::label(static_cast<long long>(report.finalBody().size()));
	}

	// The line a side has at a place, '' past its end.
	std::string lineAt(const Strings& lines, std::size_t index, std::size_t end) {
		if(index >= end) return "";
		return lines[index];
	}
}

void httpComparison::write() const {
	const std::vector<field> compared = fields();
	ftReport::verdict(sentence(compared));
	ftReport::label("A = " + a.requested() + "\n");
	ftReport::label("B = " + b.requested() + "\n");
	for(const field& field : compared) writeField(field);
	ftReport::label(text::padRight("time:", HEADING_WIDTH) + "A " + std::to_string(a.totalMilliseconds()) + " ms, B "
		+ std::to_string(b.totalMilliseconds()) + " ms\n");
	writeBodies();
	writeNotes();
}

std::vector<httpComparison::field> httpComparison::fields() const {
	std::vector<field> fields = {{"status", a.statusText(), b.statusText(),
		std::to_string(a.status()), std::to_string(b.status())}};
	if(a.wasRedirected() || b.wasRedirected()) {
		const std::string pathA = urlText::afterHost(a.finalUrl());
		const std::string pathB = urlText::afterHost(b.finalUrl());
		fields.push_back({"final url", pathA, pathB, pathA, pathB});
	}
	fields.push_back({"content-type", orNone(a.mediaType()), orNone(b.mediaType()), a.mediaType(), b.mediaType()});
	fields.push_back({"size", bodySize(a), bodySize(b),
		std::to_string(a.finalBody().size()), std::to_string(b.finalBody().size())});
	for(const std::string& name : COMPARED_HEADERS) {
		const std::string valueA = a.header(name);
		const std::string valueB = b.header(name);
		if(!valueA.empty() || !valueB.empty()) fields.push_back({name, orNone(valueA), orNone(valueB), valueA, valueB});
	}
	return fields;
}

std::string httpComparison::sentence(const std::vector<field>& fields) const {
	Strings differences;
	for(const field& field : fields) {
		if(field.name != "size" && field.rawA != field.rawB) differences.push_back(field.name);
	}
	const bool sameBody = a.finalBody() == b.finalBody();
	if(!sameBody) differences.push_back("body");
	const std::string opening = a.method() + " " + urlText::afterHost(a.url()) + ": A and B ";
	if(differences.empty()) {
		return opening + "match: " + std::to_string(a.status()) + ", " + orNone(a.mediaType()) + ", the same body ("
			+ bodySize(a) + ")";
	}
	std::string sentence = opening + "differ in " + text::join(", ", differences);
	if(sameBody) sentence += ", and the bodies match";
	return sentence;
}

void httpComparison::writeField(const field& field) {
	const std::string heading = text::padRight(field.name + ":", HEADING_WIDTH);
	if(field.rawA == field.rawB) {
		ftReport::label(heading + field.shownA + " (both)\n");
		return;
	}
	ftReport::row(heading + "A " + field.shownA + ", B " + field.shownB + "\n",
		field.name + "\t" + field.rawA + "\t" + field.rawB + "\n");
}

void httpComparison::writeNotes() const {
	if(!a.cut().empty()) ftReport::note("the answer of A broke off: " + a.cut());
	if(!b.cut().empty()) ftReport::note("the answer of B broke off: " + b.cut());
	if(a.wasUnverified()) httpReport::noteUnverified(a.host());
}

void httpComparison::writeBodies() const {
	if(a.finalBody() == b.finalBody()) {
		ftReport::label("body:         the same\n");
		return;
	}
	const std::string bodyA = a.readableBody().text;
	const std::string bodyB = b.readableBody().text;
	if(!httpBodyView::isText(bodyA) || !httpBodyView::isText(bodyB)) {
		ftReport::label("body:         different bytes, not text\n");
		return;
	}
	const Json::Parsed jsonA = exactNumbers::parsed(bodyA);
	const Json::Parsed jsonB = exactNumbers::parsed(bodyB);
	if(!jsonA.isValid() || !jsonB.isValid() || !httpBodyView::isJson(a.mediaType())) {
		writeLineDifferences(httpBodyView::textLines(bodyA, a.mediaType()),
			httpBodyView::textLines(bodyB, b.mediaType()));
		return;
	}
	writeKeyDifferences(leavesOf(jsonA.value), leavesOf(jsonB.value));
}

httpComparison::jsonLeaves httpComparison::leavesOf(const Json& value) {
	jsonLeaves leaves;
	leafWalk::over(value, [&leaves](const std::string& path, const Json& leaf) {
		leaves[path] = exactNumbers::restored(leaf.plain());
	});
	return leaves;
}

void httpComparison::writeKeyDifferences(const jsonLeaves& leavesA, const jsonLeaves& leavesB) {
	struct difference {
		std::string shown;
		std::string data;
	};
	std::vector<difference> differences;
	for(const auto& [path, value] : leavesA) {
		const std::string* other = leavesB.find(path);
		if(other == nullptr) {
			differences.push_back({"only in A  " + path + ": " + value, path + "\t" + value + "\t"});
		} else if(*other != value) {
			differences.push_back({"changed  " + path + ": A " + value + ", B " + *other,
				path + "\t" + value + "\t" + *other});
		}
	}
	for(const auto& [path, value] : leavesB) {
		if(!leavesA.has(path)) differences.push_back({"only in B  " + path + ": " + value, path + "\t\t" + value});
	}
	const std::size_t count = differences.size();
	if(count == 0) {
		ftReport::label("body:         the bytes differ, the JSON values are the same\n");
		return;
	}
	ftReport::label("body: JSON, " + quantity::of(count, "key differs", "keys differ") + ":\n");
	for(std::size_t index = 0; index < std::min(count, SHOWN_KEYS); index++) {
		ftReport::row("  " + utf8Text::clipped(differences[index].shown, LINE_CLIP) + "\n",
			differences[index].data + "\n");
	}
	if(count > SHOWN_KEYS) ftReport::note(quantity::of(count - SHOWN_KEYS, "more key differs", "more keys differ"));
}

// The lines both bodies share at the start and at the end are dropped; what is left between them is where they
// differ, shown pairwise from the first differing line.
void httpComparison::writeLineDifferences(const Strings& linesA, const Strings& linesB) {
	const std::size_t countA = linesA.size();
	const std::size_t countB = linesB.size();
	const auto firstDifferent = std::mismatch(linesA.begin(), linesA.end(), linesB.begin(), linesB.end()).first;
	const auto start = static_cast<std::size_t>(firstDifferent - linesA.begin());
	std::size_t endA = countA;
	std::size_t endB = countB;
	while(endA > start && endB > start && linesA[endA - 1] == linesB[endB - 1]) {
		endA--;
		endB--;
	}
	const std::size_t differing = std::max(endA, endB) - start;
	if(differing == 0) {
		ftReport::label("body:         the bytes differ, the text is the same\n");
		return;
	}
	ftReport::label("body: the text differs from line " + std::to_string(start + 1) + " (A has "
		+ std::to_string(countA) + " lines, B has " + std::to_string(countB) + "):\n");
	for(std::size_t index = start; index < start + std::min(differing, SHOWN_LINES); index++) {
		const std::string number = std::to_string(index + 1);
		const std::string lineA = lineAt(linesA, index, endA);
		const std::string lineB = lineAt(linesB, index, endB);
		std::string shown;
		if(index < endA) shown += "  A " + number + ": " + utf8Text::clipped(lineA, LINE_CLIP) + "\n";
		if(index < endB) shown += "  B " + number + ": " + utf8Text::clipped(lineB, LINE_CLIP) + "\n";
		ftReport::row(shown, "line " + number + "\t" + lineA + "\t" + lineB + "\n");
	}
	if(differing > SHOWN_LINES) ftReport::note(std::to_string(differing - SHOWN_LINES) + " more differing lines");
}
