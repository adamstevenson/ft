#include "listingNotes.h"

#include "decodedFile.h"
#include "files.h"
#include "ftReport.h"
#include "lineBreaks.h"
#include "orderedMap.h"
#include "regex.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
	constexpr std::size_t MOST_MIXED_FILES = 200;
	constexpr std::size_t ENDING_BYTES = 65536;
	constexpr std::size_t FILES_SHOWN = 5;
	constexpr std::size_t NAMES_SHOWN = 3;
	constexpr std::size_t MARKS_SHOWN = 5;
	// An extension or digit-shape mark needs this many names ending in it to read as a rule; a symbol mark needs one.
	constexpr std::size_t RULE_ENDERS = 2;
	// The fewest files listed for the note on size and age. Fewer are seen at once and picked without slips; past about
	// twenty rows a reader loses the place, and on a short listing the note is only read past.
	constexpr long long FEWEST_FILES = 20;
	constexpr long long DAY = 86400;

	const std::string CLOSING_SYMBOL = "~[^\\w.]$~u";
	// The digits that end a name's stem, joined by - _ . or :, or one run of four or more: a date, a version, a stamp.
	const std::string TRAILING_DIGITS = "~(?<!\\d)(?:\\d+(?:[-_.:]\\d+)+|\\d{4,})$~";
	const std::string DIGIT = "~\\d~";

	bool isDigit(char byte) {
		return byte >= '0' && byte <= '9';
	}

	// "LF", "CRLF (Windows)" or "mixed" for a text file with line breaks; '' for a binary file, one without a
	// break, or one that cannot be read.
	std::string endingOf(const std::string& path) {
		if(!files::isFile(path) || files::isLink(path)) return "";
		const std::string bytes = files::readPart(path, 0, ENDING_BYTES).value_or("");
		if(decodedFile::looksBinary(bytes)) return "";
		const lineBreaks breaks = lineBreaks::in(bytes);
		if(breaks.crlf() > 0 && breaks.lf() > 0) return "mixed";
		if(breaks.crlf() > 0) return "CRLF (Windows)";
		if(breaks.lf() > 0) return "LF";
		return "";
	}

	std::string extensionOf(const std::string& name) {
		const std::size_t dot = name.rfind('.');
		if(dot == text::npos || dot == 0 || dot == name.size() - 1) return "";
		return name.substr(dot);
	}

	// What a name ends in: its closing symbol (~, #) alone, else its extension with the dot and the digit shape that
	// ends its stem (invoice-2026-03-14.csv: .csv and 0000-00-00.csv); none for a name with neither.
	Strings endMarks(const std::string& name) {
		if(name.empty()) return {};
		const char last = name.back();
		const bool isPlain = std::isalnum(static_cast<unsigned char>(last)) != 0 || last == '_' || last == '.';
		if(!isPlain) {
			if(const auto symbol = regex::first(CLOSING_SYMBOL, name)) return {(*symbol)[0]};
		}
		Strings marks;
		const std::string extension = extensionOf(name);
		if(!extension.empty()) marks.push_back(extension);
		const std::string stem = name.substr(0, name.size() - extension.size());
		if(!isDigit(stem.back())) return marks;
		const auto digits = regex::first(TRAILING_DIGITS, stem);
		if(digits) marks.push_back(regex::replace(DIGIT, "0", (*digits)[0]) + extension);
		return marks;
	}

	bool isShape(const std::string& mark) {
		return isDigit(mark[0]);
	}

	bool isSymbol(const std::string& mark) {
		return mark[0] != '.' && !isShape(mark);
	}

	// 0000-00-00.csv without its extension; a trailing .0 is part of the digits (0.0.0), not an extension.
	std::string shapeDigits(const std::string& mark) {
		const std::string extension = extensionOf(mark);
		if(text::trim(extension, ".0").empty()) return mark;
		return mark.substr(0, mark.size() - extension.size());
	}

	struct markedName {
		std::string name;
		Strings marks;
	};

	// How many names end in each mark, for the marks enough of them do.
	orderedMap<std::string, std::size_t> endersByMark(const std::vector<markedName>& names) {
		orderedMap<std::string, std::size_t> counts;
		for(const markedName& named : names) {
			for(const std::string& mark : named.marks) counts[mark]++;
		}
		orderedMap<std::string, std::size_t> rules;
		for(const auto& [mark, enders] : counts) {
			if(enders >= RULE_ENDERS || isSymbol(mark)) rules[mark] = enders;
		}
		return rules;
	}

	// Finds the marks a name holds without ending in them. An extension counts where a dot follows it (notes.tmp.md,
	// not notes.tmpl); a symbol anywhere; a digit shape wherever its digits stand apart from other digits
	// (2026-04-01-totals.csv). The parts of each name are looked up among the marks, since numbered files have about
	// as many marks as names and trying each mark on each name takes the square of their number.
	class heldMarks {
	public:
		explicit heldMarks(const orderedMap<std::string, std::size_t>& rules) {
			for(const auto& [mark, enders] : rules) add(mark);
		}

		Strings in(const markedName& named) const {
			std::unordered_set<std::string> held;
			for(const std::string& symbol : symbols) {
				if(text::contains(named.name, symbol)) held.insert(symbol);
			}
			addExtensions(named.name, held);
			addShapes(named, held);
			for(const std::string& own : named.marks) held.erase(own);
			return Strings(held.begin(), held.end());
		}

	private:
		Strings symbols;
		std::unordered_set<std::string> extensions;
		std::unordered_map<std::string, Strings> shapesByDigits;

		void add(const std::string& mark) {
			if(isShape(mark)) {
				shapesByDigits[shapeDigits(mark)].push_back(mark);
			} else if(isSymbol(mark)) {
				symbols.push_back(mark);
			} else {
				extensions.insert(mark);
			}
		}

		void addExtensions(const std::string& name, std::unordered_set<std::string>& held) const {
			std::size_t dot = name.find('.');
			while(dot != text::npos) {
				const std::size_t next = name.find('.', dot + 1);
				if(next == text::npos) return;
				const std::string part = name.substr(dot, next - dot);
				if(extensions.contains(part)) held.insert(part);
				dot = next;
			}
		}

		void addShapes(const markedName& named, std::unordered_set<std::string>& held) const {
			if(shapesByDigits.empty()) return;
			// A name whose stem ends in the same digits holds them in the same place: only its extension differs.
			std::unordered_set<std::string> ownDigits;
			for(const std::string& own : named.marks) {
				if(isShape(own)) ownDigits.insert(shapeDigits(own));
			}
			for(const std::string& digits : digitParts(named.name)) {
				const auto shapes = shapesByDigits.find(digits);
				if(shapes == shapesByDigits.end() || ownDigits.contains(digits)) continue;
				held.insert(shapes->second.begin(), shapes->second.end());
			}
		}

		// Every run of digits in a name, and every stretch of runs joined by one - _ . or :, its digits written as 0:
		// 0000-00, 0000, 00 for 2026-03.
		static Strings digitParts(const std::string& name) {
			Strings parts;
			std::string stretch;
			std::vector<std::size_t> starts;
			const std::size_t size = name.size();
			for(std::size_t at = 0; at < size; at++) {
				const bool isAfterDigit = !stretch.empty() && stretch.back() == '0';
				if(isDigit(name[at])) {
					if(!isAfterDigit) starts.push_back(stretch.size());
					stretch += '0';
					if(at + 1 < size && isDigit(name[at + 1])) continue;
					for(const std::size_t start : starts) parts.push_back(stretch.substr(start));
				} else if(isAfterDigit && text::contains("-_.:", name.substr(at, 1))) {
					stretch += name[at];
				} else {
					stretch.clear();
					starts.clear();
				}
			}
			return parts;
		}
	};

	std::string described(const std::string& mark) {
		if(isShape(mark)) return mark + " (0 for any digit)";
		return mark;
	}

	std::string heldPart(const std::string& mark) {
		if(isShape(mark)) return "its digits";
		return mark;
	}

	// The files' names, each once.
	std::vector<markedName> namesOf(const Strings& paths) {
		std::vector<markedName> names;
		std::unordered_set<std::string> met;
		for(const std::string& path : paths) {
			const std::string name = files::nameOf(path);
			if(met.insert(name).second) names.push_back({name, endMarks(name)});
		}
		return names;
	}

	// "notes.tmp.md only holds .tmp, where the other 3 end in it", '' when no one name differs so from all the others.
	// A date is left to the server's note, which also knows the files taken by earlier calls.
	std::string oddOneWords(const std::vector<markedName>& names) {
		const orderedMap<std::string, std::size_t> rules = endersByMark(names);
		const heldMarks held(rules);
		for(const markedName& named : names) {
			for(const std::string& mark : held.in(named)) {
				const std::size_t enders = rules.get(mark);
				if(isShape(mark) || enders < RULE_ENDERS || enders + 1 != names.size()) continue;
				return shownPath::onOneLine(named.name) + " only holds " + mark + ", where the other "
					+ std::to_string(enders) + " end in it";
			}
		}
		return "";
	}

	Strings firstFew(const Strings& texts, std::size_t most) {
		return Strings(texts.begin(), texts.begin() + static_cast<std::ptrdiff_t>(std::min(texts.size(), most)));
	}
}

std::string lineEndingMix::note(const Strings& paths) {
	if(paths.size() > MOST_MIXED_FILES) return "";
	orderedMap<std::string, Strings> byEnding;
	std::size_t texts = 0;
	for(const std::string& path : paths) {
		const std::string ending = endingOf(path);
		if(ending.empty()) continue;
		byEnding[ending].push_back(shownPath::of(path));
		texts++;
	}
	if(byEnding.size() < 2) return "";
	byEnding.sort([](const auto& left, const auto& right) { return left.second.size() < right.second.size(); });
	const std::string common = byEnding.back().first;
	std::string words;
	for(const auto& [ending, files] : byEnding) {
		if(ending == common) continue;
		std::string verb = "have";
		if(files.size() == 1) verb = "has";
		words += std::to_string(files.size()) + " of these " + std::to_string(texts) + " text files " + verb + " "
			+ ending + " line endings: " + text::join(", ", firstFew(files, FILES_SHOWN)) + "; ";
	}
	return words + "the rest " + common;
}

std::string nameLookAlikes::note(const Strings& paths) {
	const std::vector<markedName> names = namesOf(paths);
	const orderedMap<std::string, std::size_t> rules = endersByMark(names);
	const heldMarks held(rules);
	std::unordered_map<std::string, Strings> namesHolding;
	for(const markedName& named : names) {
		for(const std::string& mark : held.in(named)) {
			namesHolding[mark].push_back(shownPath::onOneLine(named.name));
		}
	}
	if(namesHolding.empty()) return "";
	Strings clauses;
	for(const auto& [mark, enders] : rules) {
		const auto alike = namesHolding.find(mark);
		if(alike == namesHolding.end() || clauses.size() == MARKS_SHOWN) continue;
		clauses.push_back(quantity::of(enders, "name ends", "names end") + " in "
			+ described(mark) + " and "
			+ quantity::of(alike->second.size(), "holds", "hold") + " " + heldPart(mark)
			+ " elsewhere (" + text::join(", ", firstFew(alike->second, NAMES_SHOWN)) + ")");
	}
	const std::size_t more = namesHolding.size() - clauses.size();
	if(more > 0) {
		clauses.push_back(quantity::of(more, "more ending has", "more endings have")
			+ " look-alikes");
	}
	return text::join("; ", clauses) + ": name= or regex= picks the files by the rule, in this call"
		+ toolMentions::advice(" and in ", " and ", {"ft_rm", "ft_mv"})
		+ toolMentions::advice(" (ft_mv regex= puts the groups in the destination as {1}, {2})")
		+ "; a pick made from the rows by eye is how a look-alike gets taken";
}

std::string nameLookAlikes::verdict(const std::string& change, const Strings& taken) {
	const std::string odd = oddOneWords(namesOf(taken));
	if(odd.empty()) return change + ftReport::DONE;
	return odd + "; " + change;
}

bool nameLookAlikes::endsInShape(const std::string& name) {
	const Strings marks = endMarks(name);
	return std::any_of(marks.begin(), marks.end(), isShape);
}

nameLookAlikes::sameEnding nameLookAlikes::endingAlike(const Strings& matched, const Strings& passedOver) {
	sameEnding alike;
	if(passedOver.empty()) return alike;
	std::vector<markedName> names;
	for(const std::string& path : matched) {
		const std::string name = files::nameOf(path);
		names.push_back({name, endMarks(name)});
	}
	const orderedMap<std::string, std::size_t> rules = endersByMark(names);
	std::unordered_set<std::string> met;
	for(const std::string& path : passedOver) {
		for(const std::string& mark : endMarks(files::nameOf(path))) {
			if(!isShape(mark) || !rules.has(mark)) continue;
			if(alike.shape.empty()) alike.shape = mark;
			if(met.insert(path).second) alike.paths.push_back(path);
		}
	}
	return alike;
}

std::string nameLookAlikes::sameEnding::words() const {
	if(paths.empty()) return "";
	Strings shown;
	for(const std::string& path : paths) shown.push_back(shownPath::of(path));
	std::string pronoun = "them";
	if(paths.size() == 1) pronoun = "it";
	return "; " + quantity::of(paths.size(), "more file ends", "more files end") + " in "
		+ described(shape) + " as the matches do, and the name rule passed " + pronoun + " over: "
		+ text::join(", ", firstFew(shown, NAMES_SHOWN));
}

void sizeAgeChoice::add(const struct stat& status) {
	if(!S_ISREG(status.st_mode)) return;
	const long long bytes = static_cast<long long>(status.st_size);
	const long long modified = static_cast<long long>(status.st_mtime);
	if(files == 0) {
		size = bytes;
		oldest = modified;
		newest = modified;
	}
	files++;
	sizesDiffer = sizesDiffer || bytes != size;
	oldest = std::min(oldest, modified);
	newest = std::max(newest, modified);
}

// Whether there are enough files, of more than one size or of ages a day or more apart, for a pick to matter.
bool sizeAgeChoice::isSpread() const {
	return files >= FEWEST_FILES && (sizesDiffer || newest - oldest > DAY);
}

std::string sizeAgeChoice::note(const flagValues& flags) const {
	if(flags.has("--size") || flags.has("--newer") || flags.has("--older") || !isSpread()) return "";
	return "to keep only the files over a size or not modified for a time, size=+<N>c (over N bytes) and older=<N>d"
		" (not modified in the last N days; newer= the other way) select them in this call; a pick made from the rows"
		" by eye" + std::string(NOTE_END);
}

std::string sizeAgeChoice::listingNote() const {
	if(!isSpread()) return "";
	return toolMentions::advice("to count the files over a size or not modified for a time, ft_find size=+<N>c (over N"
		" bytes) and older=<N>d (not modified in the last N days; newer= the other way) selects them in one call; a"
		" pick made from these rows by eye" + std::string(NOTE_END));
}
