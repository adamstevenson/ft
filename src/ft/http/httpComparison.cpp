#include "httpComparison.h"

#include "exactNumbers.h"
#include "ftReport.h"
#include "leafWalk.h"
#include "regex.h"
#include "urlParts.h"
#include "wording.h"

#include <algorithm>

namespace {
	const Strings COMPARED_HEADERS = {"location", "cache-control", "server"};
	// An answer may give it on several lines, which count as one list.
	const std::string LISTED_HEADER = "cache-control";
	const std::string CHARSET = "~;\\s*charset\\s*=\\s*[\"']?([^\\s\"';]+)~i";
	const std::string WWW = "www.";
	constexpr int HTTPS_PORT = 443;
	constexpr std::size_t SHOWN_LINES = 4;
	constexpr std::size_t SHOWN_KEYS = 15;
	constexpr std::size_t LINE_CLIP = 160;
	// How much of a line or a value is shown before the first byte that differs, where that one lies past the clip.
	constexpr std::size_t SHOWN_BEFORE = 40;
	constexpr std::size_t HEADING_WIDTH = 14;

	std::string orNone(const std::string& value) {
		if(value.empty()) return "(none)";
		return value;
	}

	std::string bodySize(const httpReport& report) {
		return byteSize::label(static_cast<long long>(report.finalBody().size()));
	}

	// An answer to HEAD has no body, only the size the server announces, if any.
	bool isHead(const httpReport& report) {
		return report.method() == "HEAD";
	}

	std::string announcedSize(const httpReport& report) {
		const std::string announced = report.header("content-length");
		if(announced.empty()) return "not announced";
		return byteSize::exact(text::toInteger(announced));
	}

	std::string withoutWww(const std::string& host) {
		if(text::startsWith(host, WWW)) return host.substr(WWW.size());
		return host;
	}

	// Whether the side ended on the site it was asked from: its host, with www. or without, on the same port or gone
	// from http to https. A name asked for at the url's address is its host as well.
	bool endedAtHome(const httpReport& report) {
		const urlParts asked = urlParts::of(report.url()).value_or(urlParts());
		const urlParts ended = urlParts::of(report.finalUrl()).value_or(urlParts());
		Strings hosts = {withoutWww(text::lower(asked.host))};
		if(!report.host().empty()) hosts.push_back(withoutWww(urlText::lowerHost("http://" + report.host())));
		if(!text::isOneOf(withoutWww(text::lower(ended.host)), hosts)) return false;
		if(ended.portOrDefault() == asked.portOrDefault()) return true;
		return text::lower(asked.scheme) == "http" && text::lower(ended.scheme) == "https"
			&& ended.portOrDefault() == HTTPS_PORT;
	}

	// The path alone of a side that ended on its own site, as the two sites differ anyway; else the whole url.
	std::string endOf(const httpReport& report) {
		if(endedAtHome(report)) return urlText::afterHost(report.finalUrl());
		return report.finalUrl();
	}

	// The charset the Content-Type names, '' for none.
	std::string charsetOf(const httpReport& report) {
		const std::optional<regex::match> found = regex::first(CHARSET, report.header("content-type"));
		if(!found) return "";
		const std::string charset = text::lower((*found)[1]);
		if(charset == "utf8") return "utf-8";
		return charset;
	}

	// One text of each side.
	struct sides {
		std::string a;
		std::string b;
	};

	// The media types, with the charsets where these are all that differs.
	sides contentTypes(const httpReport& a, const httpReport& b) {
		const sides types = {a.mediaType(), b.mediaType()};
		const sides charsets = {charsetOf(a), charsetOf(b)};
		if(types.a != types.b || charsets.a == charsets.b || charsets.a.empty() || charsets.b.empty()) return types;
		return {types.a + "; charset=" + charsets.a, types.b + "; charset=" + charsets.b};
	}

	// Both clipped. Two that read the same up to the clip are shown from shortly before they differ.
	sides clippedSides(const std::string& a, const std::string& b) {
		const auto firstDifferent = std::mismatch(a.begin(), a.end(), b.begin(), b.end()).first;
		const auto offset = static_cast<std::size_t>(firstDifferent - a.begin());
		if(offset < utf8Text::charStart(a, LINE_CLIP)) {
			return {utf8Text::clipped(a, LINE_CLIP), utf8Text::clipped(b, LINE_CLIP)};
		}
		const std::size_t start = utf8Text::charStart(a, offset - SHOWN_BEFORE);
		return {"…" + utf8Text::clipped(std::string_view(a).substr(start), LINE_CLIP),
			"…" + utf8Text::clipped(std::string_view(b).substr(start), LINE_CLIP)};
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
		const std::string endA = endOf(a);
		const std::string endB = endOf(b);
		fields.push_back({"final url", endA, endB, endA, endB});
	}
	const sides types = contentTypes(a, b);
	fields.push_back({"content-type", orNone(types.a), orNone(types.b), types.a, types.b});
	if(isHead(a)) {
		fields.push_back({"size", announcedSize(a), announcedSize(b),
			a.header("content-length"), b.header("content-length")});
	} else {
		fields.push_back({"size", bodySize(a), bodySize(b),
			std::to_string(a.finalBody().size()), std::to_string(b.finalBody().size())});
	}
	for(const std::string& name : COMPARED_HEADERS) {
		std::string valueA = a.header(name);
		std::string valueB = b.header(name);
		if(name == LISTED_HEADER) {
			valueA = a.joinedHeader(name);
			valueB = b.joinedHeader(name);
		}
		if(!valueA.empty() || !valueB.empty()) fields.push_back({name, orNone(valueA), orNone(valueB), valueA, valueB});
	}
	return fields;
}

std::string httpComparison::sentence(const std::vector<field>& fields) const {
	const bool hasBodies = !isHead(a);
	Strings differences;
	for(const field& field : fields) {
		// The size of a body says no more than the body itself.
		const bool isToldByBody = hasBodies && field.name == "size";
		if(!isToldByBody && field.rawA != field.rawB) differences.push_back(field.name);
	}
	const bool sameBody = a.finalBody() == b.finalBody();
	if(!sameBody) differences.push_back("body");
	const std::string opening = a.method() + " " + urlText::afterHost(a.url()) + ": A and B ";
	if(differences.empty()) {
		const std::string match = opening + "match: " + std::to_string(a.status()) + ", " + orNone(a.mediaType());
		if(!hasBodies) return match + ", no body (HEAD)";
		return match + ", the same body (" + bodySize(a) + ")";
	}
	std::string sentence = opening + "differ in " + text::join(", ", differences);
	if(hasBodies && sameBody) sentence += ", and the bodies match";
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
	if(isHead(a)) {
		ftReport::label("body:         no body (HEAD)\n");
		return;
	}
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
	if(httpBodyView::isJson(a.mediaType()) || httpBodyView::isJson(b.mediaType())) {
		const Json::Parsed jsonA = exactNumbers::parsed(bodyA);
		const Json::Parsed jsonB = exactNumbers::parsed(bodyB);
		if(jsonA.isValid() && jsonB.isValid()) {
			writeKeyDifferences(leavesOf(jsonA.value), leavesOf(jsonB.value));
			return;
		}
	}
	writeLineDifferences(httpBodyView::textLines(bodyA, a.mediaType()), httpBodyView::textLines(bodyB, b.mediaType()));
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
			differences.push_back({utf8Text::clipped("only in A  " + path + ": " + value, LINE_CLIP),
				path + "\t" + value + "\t"});
		} else if(*other != value) {
			const sides shown = clippedSides(value, *other);
			differences.push_back({"changed  " + utf8Text::middleClipped(path, LINE_CLIP) + ": A " + shown.a + ", B "
				+ shown.b, path + "\t" + value + "\t" + *other});
		}
	}
	for(const auto& [path, value] : leavesB) {
		if(leavesA.has(path)) continue;
		differences.push_back({utf8Text::clipped("only in B  " + path + ": " + value, LINE_CLIP),
			path + "\t\t" + value});
	}
	const std::size_t count = differences.size();
	if(count == 0) {
		ftReport::label("body:         the bytes differ, the JSON values are the same\n");
		return;
	}
	ftReport::label("body: JSON, " + quantity::of(count, "key differs", "keys differ") + ":\n");
	for(std::size_t index = 0; index < count; index++) {
		std::string shown;
		if(index < SHOWN_KEYS) shown = "  " + differences[index].shown + "\n";
		ftReport::row(shown, differences[index].data + "\n");
	}
	if(count > SHOWN_KEYS) ftReport::note(quantity::of(count - SHOWN_KEYS, "more key differs", "more keys differ"));
}

// The lines both bodies share at the start and at the end are dropped; what is left between them is where they
// differ, shown pairwise from the first differing line. The data has every pair.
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
	for(std::size_t index = start; index < start + differing; index++) {
		const std::string number = std::to_string(index + 1);
		const std::string lineA = lineAt(linesA, index, endA);
		const std::string lineB = lineAt(linesB, index, endB);
		std::string shown;
		if(index < start + SHOWN_LINES) {
			const sides clipped = clippedSides(lineA, lineB);
			if(index < endA) shown += "  A " + number + ": " + clipped.a + "\n";
			if(index < endB) shown += "  B " + number + ": " + clipped.b + "\n";
		}
		ftReport::row(shown, "line " + number + "\t" + lineA + "\t" + lineB + "\n");
	}
	if(differing > SHOWN_LINES) ftReport::note(std::to_string(differing - SHOWN_LINES) + " more differing lines");
}
