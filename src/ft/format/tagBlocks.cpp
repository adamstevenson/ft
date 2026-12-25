#include "tagBlocks.h"

#include "alikeReadings.h"
#include "openElements.h"
#include "regex.h"

#include <algorithm>
#include <iterator>
#include <list>

namespace {
	// A tag that starts the line, or one behind other text that has an attribute: a script's list<item> and i<n have
	// none, and '<b class="x">' in quotes is a text of it.
	const std::string OPENING_TAG = "~^\\s*<([^\\s\\d/>\"'=<!?][^\\s/>\"'=<]*)"
		"|(?<!['\"`])<([^\\W\\d][\\w:.-]*)\\s+[\\w:@.-]+\\s*=~";

	// Elements that one scanner follows.
	struct reading {
		tagScanner scanner;
		openElements elements;

		bool isAlike(const reading& other) const { return scanner.isAlike(other.scanner); }
		void join(reading&& other) { elements.join(std::move(other.elements)); }
	};

	// Whether nothing else stands on its lines.
	bool isAlone(const lineViews& lines, const tagReader::piece& piece) {
		return lineShape::isBlank(lines[piece.start.line].substr(0, piece.start.at))
			&& lineShape::isBlank(lines[piece.end.line].substr(piece.end.at));
	}

	// Whether a piece stands for the lines it is on. An element inside a line of text does not, nor does a line of
	// comment inside an element: the element around them does.
	bool isBlock(const lineViews& lines, const tagReader::piece& piece, bool isInElement) {
		if(piece.end.line > piece.start.line) return true;
		return isAlone(lines, piece) && (!piece.name.empty() || !isInElement);
	}
}

std::vector<lineBlock> tagBlocks::openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const {
	std::vector<lineBlock> elements;
	std::vector<std::size_t> tagsAt;
	std::vector<std::size_t> withoutTag;
	for(const std::size_t start : starts) {
		const std::optional<regex::match> opened = regex::first(OPENING_TAG, lines[start]);
		if(!opened) {
			withoutTag.push_back(start);
			continue;
		}
		const std::string name = (*opened)[1] + (*opened)[2];
		elements.push_back({start, start, "no </" + name + "> closes it — showing its first line"});
		tagsAt.push_back(lines[start].find('<', static_cast<std::size_t>(opened->offset())));
	}
	findEnds(lines, tagsAt, elements);
	const std::vector<lineBlock> blocks = scripts.openedAtEach(lines, withoutTag);
	std::vector<lineBlock> found;
	found.reserve(starts.size());
	std::merge(elements.begin(), elements.end(), blocks.begin(), blocks.end(), std::back_inserter(found),
		[](const lineBlock& left, const lineBlock& right) { return left.first < right.first; });
	return found;
}

// Each element is read as though the markup began with its tag. A scanner that meets the tag reads on as one that
// starts there would; a tag that all of them passed over, in a comment or a value left open, gets a scanner of its own.
void tagBlocks::findEnds(const lineViews& lines, const std::vector<std::size_t>& tagsAt,
	std::vector<lineBlock>& found) const {
	std::list<reading> readings;
	const std::size_t lineCount = lines.size();
	const std::size_t tagCount = tagsAt.size();
	std::size_t begun = 0;
	std::size_t index = 0;
	while(index < lineCount && (begun < tagCount || !readings.empty())) {
		if(readings.empty()) index = found[begun].first;
		const bool begins = begun < tagCount && found[begun].first == index;
		bool isMet = false;
		for(auto& [scanner, elements] : readings) {
			elements.forgetBefore(index);
			if(begins) elements.await(begun, {index, tagsAt[begun]});
			scanner.readLine(lines[index], elements);
			if(begins && elements.hasMet(scanner)) isMet = true;
		}
		if(begins && !isMet) {
			auto& [scanner, elements] = readings.emplace_back(
				reading{tagScanner(names, index), openElements(names, found)});
			elements.await(begun, {index, tagsAt[begun]});
			scanner.readLine(lines[index], elements, tagsAt[begun]);
			elements.hasMet(scanner);
		}
		if(begins) begun++;
		alikeReadings::join(readings);
		readings.remove_if([](const reading& each) { return each.elements.isEmpty(); });
		index++;
	}
}

std::vector<lineSpan> tagBlocks::all(const lineViews& lines) const {
	std::vector<lineSpan> spans;
	tagReader reader(names, [&](const tagReader::piece& ended) {
		if(isBlock(lines, ended, reader.isInElement())) spans.push_back({ended.start.line, ended.end.line});
		if(text::isOneOf(ended.name, names.raw)) addScript(lines, ended, spans);
	});
	for(const std::string_view line : lines) reader.readLine(line);
	return spans;
}

const codeLexis* tagBlocks::language() const {
	static const codeLexis markup{.lineComments = {}, .hasBlockComments = false, .quotes = "", .longQuotes = "",
		.rawTextAt = rawText::ofMarkup};
	return &markup;
}

// The blocks of what stands between the element's two tags.
void tagBlocks::addScript(const lineViews& lines, const tagReader::piece& element, std::vector<lineSpan>& spans) const {
	const std::size_t first = element.contentStart.line;
	const std::size_t last = element.contentEnd.line;
	const auto start = lines.begin();
	lineViews script(start + static_cast<std::ptrdiff_t>(first), start + static_cast<std::ptrdiff_t>(last) + 1);
	script.back() = script.back().substr(0, element.contentEnd.at);
	script.front().remove_prefix(element.contentStart.at);
	for(const lineSpan& block : scripts.all(script)) spans.push_back({first + block.first, first + block.last});
}
