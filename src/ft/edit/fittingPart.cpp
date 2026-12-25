#include "fittingPart.h"

#include "lookAlikes.h"
#include "text.h"

#include <algorithm>
#include <functional>
#include <vector>

namespace {
	// Every line is taken apart, so a larger file is not looked through.
	constexpr std::size_t LARGEST_CONTENT = 1048576;
	constexpr std::size_t SHORTEST = 4;
	constexpr std::size_t MOST_LONGER = 3;
	constexpr double LEAST_SIMILAR_PERCENT = 70;

	// A line without its backslashes and unseen signs, its spaces plain, and where each byte of it stands in the line; the
	// line's end last.
	struct bareLine {
		std::string text;
		std::vector<std::size_t> places;

		explicit bareLine(std::string_view line) {
			std::size_t offset = 0;
			while(offset < line.size()) {
				const lookAlikes::character found = lookAlikes::at(line, offset);
				const char32_t read = lookAlikes::readAs(found.code);
				if(read != found.code) {
					const char plain = static_cast<char>(read);
					if(plain != '\0') add({&plain, 1}, offset);
				} else if(found.code != '\\') {
					add(line.substr(offset, found.length), offset);
				}
				offset += found.length;
			}
			places.push_back(line.size());
		}

		void add(std::string_view bytes, std::size_t offset) {
			text += bytes;
			places.insert(places.end(), bytes.size(), offset);
		}
	};

	// Visits each line with its number until the visit answers false.
	void eachLine(std::string_view content, const std::function<bool(long long, std::string_view)>& visit) {
		long long number = 0;
		std::size_t offset = 0;
		while(offset < content.size()) {
			const std::size_t end = std::min(content.find('\n', offset), content.size());
			number++;
			if(!visit(number, text::trimmed(content.substr(offset, end - offset), "\r"))) return;
			offset = end + 1;
		}
	}

	struct stretch {
		std::size_t from;
		std::size_t length;
	};

	// The parts of a line that may be the anchor with a slip in one of its halves: the other half stands in them as it is,
	// and the slip may have made its own some characters longer or shorter.
	std::vector<stretch> stretchesFor(std::string_view line, std::string_view anchor) {
		std::vector<stretch> parts;
		const std::size_t middle = anchor.size() / 2;
		const std::size_t first = line.find(anchor.substr(0, middle));
		if(first != text::npos) return {{first, anchor.size()}};
		const std::size_t second = line.find(anchor.substr(middle));
		if(second == text::npos) return parts;
		const std::size_t end = second + anchor.size() - middle;
		for(std::size_t before = middle - std::min(middle, MOST_LONGER); before <= middle + MOST_LONGER; before++) {
			const std::size_t from = second - std::min(second, before);
			parts.push_back({from, end - from});
		}
		return parts;
	}

	std::string partOf(std::string_view line, const bareLine& bare, std::size_t from, std::size_t length) {
		const std::size_t start = bare.places[from];
		return std::string(line.substr(start, bare.places[std::min(from + length, bare.text.size())] - start));
	}
}

std::optional<fittingPart> fittingPart::sameButForSigns(std::string_view content, std::string_view anchorLine) {
	const bareLine anchor(anchorLine);
	if(content.size() > LARGEST_CONTENT || anchor.text.size() < SHORTEST) return std::nullopt;
	std::optional<fittingPart> found;
	eachLine(content, [&](long long number, std::string_view line) {
		const bareLine bare(line);
		const std::size_t from = bare.text.find(anchor.text);
		if(from == text::npos) return true;
		std::size_t start = bare.places[from];
		if(anchorLine.starts_with('\\')) {
			while(start > 0 && line[start - 1] == '\\') start--;
		}
		found = {number, std::string(line.substr(start, bare.places[from + anchor.text.size()] - start))};
		return false;
	});
	return found;
}

std::optional<fittingPart> fittingPart::closest(std::string_view content, std::string_view anchorLine) {
	const bareLine anchor(anchorLine);
	if(content.size() > LARGEST_CONTENT || anchor.text.size() / 2 < SHORTEST) return std::nullopt;
	std::optional<fittingPart> found;
	double most = LEAST_SIMILAR_PERCENT;
	eachLine(content, [&](long long number, std::string_view line) {
		const bareLine bare(line);
		for(const stretch& part : stretchesFor(bare.text, anchor.text)) {
			const std::string_view compared = std::string_view(bare.text).substr(part.from, part.length);
			const double percent = text::similarPercent(anchor.text, compared);
			if(percent <= most) continue;
			most = percent;
			found = {number, partOf(line, bare, part.from, part.length)};
		}
		return true;
	});
	return found;
}
