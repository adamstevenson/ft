#include "addedDeclarations.h"

#include "declarationScan.h"
#include "fileFormats.h"
#include "guardLimit.h"
#include "regex.h"
#include "text.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <set>
#include <tuple>
#include <unordered_set>
#include <vector>

namespace {
	// The most added declarations one note names.
	constexpr std::size_t SHOWN = 5;
	// The likeness of names and that of bodies, 0 to 1 each, together: below this a new declaration is no renamed one.
	constexpr double LEAST_ALIKE = 0.6;
	// The most pairs of a removed declaration and an added one that are compared for one place. More take longer than a
	// note is worth.
	constexpr std::size_t MOST_PAIRS = 250000;
	const std::string WORD = "~\\w~";
	const std::string TYPE_NAME = "~\\b(class|interface|trait|enum|struct|protocol|module)\\s+(\\w+)~";
	const std::string FUNCTION_NAME = "~\\b(?:function|def|fn|func|fun|sub)\\s+&?(?:\\([^)]*\\)\\s*)?(\\w+)~";

	struct declaration {
		long long line;
		std::string name;
		std::size_t indent;
		// Where its line starts in the file.
		std::size_t offset;
		// Whether the other side of the edit has none of this name.
		bool isOneSided = false;
	};

	using declarations = std::vector<declaration>;

	// The file before or after the edits.
	struct version {
		const std::string& content;
		declarations declared;
	};

	// The siblings either side of a declaration and the one around it, '' for none.
	struct place {
		std::string before;
		std::string after;
		std::string inside;

		bool operator<(const place& other) const {
			return std::tie(before, after, inside) < std::tie(other.before, other.after, other.inside);
		}
	};

	std::string nameOf(const std::string& header) {
		if(const std::optional<regex::match> found = regex::first(TYPE_NAME, header)) return (*found)[1] + " " + (*found)[2];
		if(const std::optional<regex::match> found = regex::first(FUNCTION_NAME, header)) return (*found)[1] + "()";
		return "";
	}

	// Each declaration that has a name, in line order.
	declarations declarationsIn(const std::string& content, const fileFormat& format) {
		const std::unique_ptr<byteStream> stream = byteStream::ofText(content);
		const declarationScan scan = declarationScan::of(*stream, format);
		declarations named;
		long long passed = 1;
		std::size_t offset = 0;
		for(const auto& [line, header] : scan.declarations()) {
			const std::string name = nameOf(header);
			if(name.empty()) continue;
			for(; passed < line; passed++) offset = content.find('\n', offset) + 1;
			named.push_back({line, name, text::leadingRun(header, " \t"), offset});
		}
		return named;
	}

	void markOneSided(declarations& side, const declarations& other) {
		std::unordered_set<std::string_view> names;
		for(const declaration& found : other) names.insert(found.name);
		for(declaration& own : side) own.isOneSided = !names.contains(own.name);
	}

	// What a walk over a side has passed, less what one further out or as far out has closed since: the outermost first,
	// each one deeper than the one before it.
	class openDeclarations {
	public:
		void pass(const declaration& next) {
			while(!open.empty() && open.back()->indent >= next.indent) open.pop_back();
			open.push_back(&next);
		}

		// The name of the one at this indentation, '' for none.
		std::string beside(std::size_t indent) const {
			for(const declaration* passed : open) {
				if(passed->indent == indent) return passed->name;
			}
			return "";
		}

		// The name of the nearest further out, '' for none.
		std::string around(std::size_t indent) const {
			for(const declaration* passed : open | std::views::reverse) {
				if(passed->indent < indent) return passed->name;
			}
			return "";
		}

	private:
		std::vector<const declaration*> open;
	};

	// By the index of each declaration the other side has not. Its neighbours are those both sides have.
	std::vector<place> placesIn(const declarations& side) {
		std::vector<place> places(side.size());
		openDeclarations above;
		for(std::size_t index = 0; const declaration& own : side) {
			place& found = places[index++];
			if(own.isOneSided) {
				found.before = above.beside(own.indent);
				found.inside = above.around(own.indent);
			} else {
				above.pass(own);
			}
		}
		openDeclarations below;
		for(std::size_t index = side.size(); index-- > 0;) {
			if(side[index].isOneSided) {
				places[index].after = below.beside(side[index].indent);
			} else {
				below.pass(side[index]);
			}
		}
		return places;
	}

	std::string placeWords(const place& found) {
		std::string container = found.inside;
		if(container.empty()) container = "the file";
		if(!found.before.empty() && !found.after.empty()) return ", between " + found.before + " and " + found.after;
		if(!found.before.empty()) return ", after " + found.before + ", last in " + container;
		if(!found.after.empty()) return ", before " + found.after + ", first in " + container;
		if(!found.inside.empty()) return ", in " + found.inside;
		return "";
	}

	using indexesByPlace = std::map<place, std::vector<std::size_t>>;

	indexesByPlace oneSidedOf(const declarations& side) {
		indexesByPlace found;
		const std::vector<place> places = placesIn(side);
		const std::size_t count = side.size();
		for(std::size_t index = 0; index < count; index++) {
			if(side[index].isOneSided) found[places[index]].push_back(index);
		}
		return found;
	}

	// A declaration as it is compared with others.
	struct comparedDeclaration {
		declaration* declared;
		// The lines with a word in them from below it to the next one.
		std::set<std::string> body;
	};

	std::set<std::string> bodyOf(const version& side, std::size_t index) {
		std::set<std::string> lines;
		const std::size_t start = side.content.find('\n', side.declared[index].offset);
		std::size_t end = side.content.size();
		if(index + 1 < side.declared.size()) end = side.declared[index + 1].offset;
		if(start == text::npos || end <= start) return lines;
		for(const std::string& line : text::split("\n", std::string_view(side.content).substr(start, end - start))) {
			if(regex::matches(WORD, line)) lines.insert(text::trim(line));
		}
		return lines;
	}

	std::vector<comparedDeclaration> comparedOf(version& side, const std::vector<std::size_t>& indexes) {
		std::vector<comparedDeclaration> compared;
		for(const std::size_t index : indexes) compared.push_back({&side.declared[index], bodyOf(side, index)});
		return compared;
	}

	double likeness(const comparedDeclaration& removed, const comparedDeclaration& added) {
		const double names = text::similarPercent(removed.declared->name, added.declared->name) / 100;
		if(removed.body.empty() || added.body.empty()) return names;
		const auto isKept = [&](const std::string& line) { return added.body.contains(line); };
		const double kept = static_cast<double>(std::ranges::count_if(removed.body, isKept));
		return names + kept / static_cast<double>(std::max(removed.body.size(), added.body.size()));
	}

	// Takes the one of these most like a removed declaration for the same one under a new name.
	void pairRenamed(const comparedDeclaration& removed, const std::vector<comparedDeclaration>& added) {
		declaration* renamed = nullptr;
		double most = LEAST_ALIKE;
		for(const comparedDeclaration& candidate : added) {
			if(!candidate.declared->isOneSided) continue;
			const double alike = likeness(removed, candidate);
			if(alike < most) continue;
			most = alike;
			renamed = candidate.declared;
		}
		if(renamed != nullptr) renamed->isOneSided = false;
	}

	// Where no more came than went, each took the place of one that went; where more came, those are renamed that are
	// like one that went, and the rest are new. Of too many to compare, none is called new.
	void leaveOutRenamed(version& before, version& after) {
		const indexesByPlace added = oneSidedOf(after.declared);
		for(const auto& [found, removed] : oneSidedOf(before.declared)) {
			const auto arrived = added.find(found);
			if(arrived == added.end()) continue;
			const std::vector<std::size_t>& came = arrived->second;
			if(came.size() <= removed.size() || came.size() > MOST_PAIRS / removed.size()) {
				for(const std::size_t index : came) after.declared[index].isOneSided = false;
				continue;
			}
			const std::vector<comparedDeclaration> candidates = comparedOf(after, came);
			for(const comparedDeclaration& gone : comparedOf(before, removed)) pairRenamed(gone, candidates);
		}
	}

	// "added subtotal() at L27, between removeItem() and calcTotal()" per declaration added.
	Strings placements(version before, version after) {
		markOneSided(before.declared, after.declared);
		markOneSided(after.declared, before.declared);
		leaveOutRenamed(before, after);
		Strings placed;
		const std::vector<place> places = placesIn(after.declared);
		const std::size_t count = after.declared.size();
		for(std::size_t index = 0; index < count; index++) {
			const declaration& added = after.declared[index];
			if(!added.isOneSided) continue;
			placed.push_back("added " + added.name + " at L" + std::to_string(added.line)
				+ placeWords(places[index]));
		}
		return placed;
	}
}

std::string addedDeclarations::words(const std::string& path, const std::string& original, const std::string& updated) {
	if(static_cast<long long>(updated.size()) > guardLimit::LARGEST_FILE || original == updated) return "";
	const fileFormat& format = fileFormats::of(path, updated);
	Strings placed = placements({original, declarationsIn(original, format)}, {updated, declarationsIn(updated, format)});
	if(placed.empty()) return "";
	std::string more;
	if(placed.size() > SHOWN) more = "; " + std::to_string(placed.size() - SHOWN) + " more";
	placed.resize(std::min(placed.size(), SHOWN));
	return text::join("; ", placed) + more
		+ " — if the task says where each goes, check it is there, and move any that is not";
}
