#include "alikeBlocks.h"

#include "text.h"
#include "toolMentions.h"

#include <algorithm>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace {
	// Shorter answers are shown as they are, so a part read for an edit always is.
	constexpr std::size_t LEAST_ROWS = 60;
	constexpr std::size_t LEAST_BYTES = 2000;
	constexpr std::size_t LEAST_BLOCKS = 8;
	constexpr std::size_t MOST_ROWS = 20000;
	// How many forms of line are tried as the first of a block.
	constexpr std::size_t MOST_STARTERS = 16;
	// A word that this many percent of the blocks share belongs to the pattern, and a block with another is an odd one.
	constexpr std::size_t SHARED_PERCENT = 90;
	// A later starter has to save this much more, since the first line of a block comes before its others.
	constexpr std::size_t BETTER_PERCENT = 95;

	const std::string OPEN = "‹";
	const std::string CLOSE = "›";
	const std::string ALIKE = " blocks are alike; their lines, given once";
	const std::string ROW_WORDS = "where blocks are alike, +4 is the line 4 below a block's first";
	const std::string WHOLE_WORDS = "; ft_show with file= and that file alone gives every line as it is, for an edit";
	// How ft_grep tags a repeated line for ft_batch.
	const std::string PIN = "x pin @";

	// What stands for a word and for a number in the form of a line.
	constexpr char WORD = '\1';
	constexpr char NUMBER = '\2';

	struct row {
		std::string line;
		long long number = 0;
		// ':' or, for a line of context, '-'.
		char mark = ':';
		std::string form;
		Strings words;
	};
	using rowList = std::vector<row>;

	// The rows from first to before end.
	struct block {
		std::size_t first;
		std::size_t end;
	};
	using blockList = std::vector<block>;

	bool isDigit(char byte) {
		return byte >= '0' && byte <= '9';
	}

	// A byte of a character beyond ASCII belongs to a word too.
	bool isWordByte(char byte) {
		return text::isWordByte(byte) || static_cast<unsigned char>(byte) >= 0x80;
	}

	// 1.25 is one number.
	std::size_t wordEnd(const std::string& line, std::size_t start) {
		const std::size_t size = line.size();
		std::size_t end = start;
		while(end < size) {
			const bool isPoint = line[end] == '.' && isDigit(line[start]) && end + 1 < size && isDigit(line[end + 1]);
			if(!isWordByte(line[end]) && !isPoint) break;
			end++;
		}
		return end;
	}

	std::optional<row> rowOf(const std::string& line) {
		const std::size_t digits = text::leadingRun(line, "0123456789");
		if(digits == 0 || digits == line.size() || (line[digits] != ':' && line[digits] != '-')) return std::nullopt;
		row read;
		read.line = line;
		read.number = text::toInteger(line);
		// 0001-service.yaml:3: begins with a file's name, whose zeros the number would lose.
		if(std::to_string(read.number) != line.substr(0, digits)) return std::nullopt;
		read.mark = line[digits];
		const std::size_t size = line.size();
		std::size_t position = digits + 1;
		while(position < size) {
			if(!isWordByte(line[position])) {
				read.form += line[position++];
				continue;
			}
			const std::size_t end = wordEnd(line, position);
			char kind = WORD;
			if(isDigit(line[position])) kind = NUMBER;
			read.form += kind;
			read.words.push_back(line.substr(position, end - position));
			position = end;
		}
		return read;
	}

	std::string linesOf(const rowList& rows, const block& part) {
		std::string lines;
		for(std::size_t index = part.first; index < part.end; index++) lines += rows[index].line + "\n";
		return lines;
	}

	// The blocks that start at each line of one form, taken apart into those alike and the others.
	class folding {
	public:
		folding(const rowList& rows, const std::string& starter) : rows(rows) {
			split(starter);
			takeCommonForm();
			findPattern();
		}

		bool isUseful() const { return alike.size() >= LEAST_BLOCKS; }

		std::string text() const {
			std::string shown = linesOf(rows, {0, blocks[0].first});
			shown += std::to_string(alike.size()) + " of " + std::to_string(blocks.size()) + ALIKE + markerWords() + ":\n";
			shown += patternLines();
			shown += "each by the number of its first line" + valueWords() + ": " + listedBlocks() + "\n";
			if(odd.empty()) return shown;
			shown += "not alike, whole (" + std::to_string(odd.size()) + "):\n";
			for(const block& other : odd) shown += linesOf(rows, other);
			return shown;
		}

	private:
		const rowList& rows;
		blockList blocks;
		blockList alike;
		blockList odd;
		// For each word of the pattern, the number of its marker, 0 for one the blocks share.
		std::vector<std::size_t> markers;
		// The word that stands behind each marker, by its place in a block.
		std::vector<std::size_t> varying;

		void split(const std::string& starter) {
			const std::size_t count = rows.size();
			for(std::size_t index = 0; index < count; index++) {
				if(rows[index].form != starter) continue;
				if(!blocks.empty()) blocks.back().end = index;
				blocks.push_back({index, count});
			}
		}

		std::string formOf(const block& part) const {
			std::string form;
			for(std::size_t index = part.first; index < part.end; index++) {
				const row& each = rows[index];
				form += std::to_string(each.number - rows[part.first].number) + each.mark + each.form + "\n";
			}
			return form;
		}

		void takeCommonForm() {
			Strings forms;
			std::unordered_map<std::string, std::size_t> counts;
			for(const block& each : blocks) {
				forms.push_back(formOf(each));
				counts[forms.back()]++;
			}
			std::string common;
			for(const std::string& form : forms) {
				if(common.empty() || counts[form] > counts[common]) common = form;
			}
			const std::size_t count = blocks.size();
			for(std::size_t index = 0; index < count; index++) {
				if(forms[index] == common) {
					alike.push_back(blocks[index]);
				} else {
					odd.push_back(blocks[index]);
				}
			}
		}

		Strings wordsOf(const block& part) const {
			Strings words;
			for(std::size_t index = part.first; index < part.end; index++) {
				words.insert(words.end(), rows[index].words.begin(), rows[index].words.end());
			}
			return words;
		}

		void findPattern() {
			if(!isUseful()) return;
			std::vector<Strings> words;
			for(const block& each : alike) words.push_back(wordsOf(each));
			markers.assign(words[0].size(), 0);
			setOddWordsApart(words);
			numberMarkers(words);
		}

		// The word at this place that enough of the blocks share.
		static std::optional<std::string> sharedWord(const std::vector<Strings>& words, std::size_t place) {
			std::unordered_map<std::string, std::size_t> counts;
			for(const Strings& each : words) {
				if(++counts[each[place]] * 100 >= words.size() * SHARED_PERCENT) return each[place];
			}
			return std::nullopt;
		}

		// Leaves the blocks, and their words, that have every shared word.
		void setOddWordsApart(std::vector<Strings>& words) {
			const std::size_t places = markers.size();
			std::vector<std::optional<std::string>> shared;
			for(std::size_t place = 0; place < places; place++) shared.push_back(sharedWord(words, place));
			blockList kept;
			std::vector<Strings> keptWords;
			const std::size_t count = alike.size();
			for(std::size_t index = 0; index < count; index++) {
				bool isAlike = true;
				for(std::size_t place = 0; place < places; place++) {
					if(shared[place] && *shared[place] != words[index][place]) isAlike = false;
				}
				if(isAlike) {
					kept.push_back(alike[index]);
					keptWords.push_back(words[index]);
				} else {
					odd.push_back(alike[index]);
				}
			}
			alike = kept;
			words = keptWords;
			std::ranges::sort(odd, {}, &block::first);
		}

		// Places that hold the same word in every block share a marker.
		void numberMarkers(const std::vector<Strings>& words) {
			std::map<Strings, std::size_t> numbers;
			const std::size_t places = markers.size();
			for(std::size_t place = 0; place < places; place++) {
				Strings column;
				for(const Strings& each : words) column.push_back(each[place]);
				if(std::ranges::adjacent_find(column, std::ranges::not_equal_to()) == column.end()) continue;
				const auto [known, isNew] = numbers.try_emplace(column, numbers.size() + 1);
				if(isNew) varying.push_back(place);
				markers[place] = known->second;
			}
		}

		std::string markerWords() const {
			if(varying.empty()) return "";
			if(varying.size() == 1) return ", " + marker(1) + " being what differs";
			return ", " + marker(1) + " to " + marker(varying.size()) + " being what differs";
		}

		std::string valueWords() const {
			if(varying.empty()) return "";
			if(varying.size() == 1) return " and its " + marker(1);
			return " and its " + marker(1) + " to " + marker(varying.size());
		}

		static std::string marker(std::size_t number) {
			return OPEN + std::to_string(number) + CLOSE;
		}

		std::string patternLines() const {
			std::string lines;
			std::size_t place = 0;
			const block& model = alike[0];
			for(std::size_t index = model.first; index < model.end; index++) {
				const row& each = rows[index];
				lines += "+" + std::to_string(each.number - rows[model.first].number) + each.mark;
				std::size_t word = 0;
				for(const char byte : each.form) {
					if(byte != WORD && byte != NUMBER) {
						lines += byte;
						continue;
					}
					if(markers[place] == 0) {
						lines += each.words[word];
					} else {
						lines += marker(markers[place]);
					}
					word++;
					place++;
				}
				lines += "\n";
			}
			return lines;
		}

		std::string listedBlocks() const {
			Strings listed;
			for(const block& each : alike) {
				const Strings words = wordsOf(each);
				std::string entry = std::to_string(rows[each.first].number);
				for(const std::size_t place : varying) entry += " " + words[place];
				listed.push_back(entry);
			}
			return text::join("; ", listed);
		}
	};

	// The forms that enough lines have, in the order they are met.
	Strings startersIn(const rowList& rows) {
		std::unordered_map<std::string, std::size_t> counts;
		for(const row& each : rows) counts[each.form]++;
		Strings starters;
		for(const row& each : rows) {
			if(starters.size() == MOST_STARTERS) break;
			std::size_t& count = counts[each.form];
			if(count >= LEAST_BLOCKS && !text::trimmed(each.form).empty()) starters.push_back(each.form);
			count = 0;
		}
		return starters;
	}

	std::string foldedRows(const rowList& rows) {
		const std::string whole = linesOf(rows, {0, rows.size()});
		if(rows.size() < LEAST_ROWS || rows.size() > MOST_ROWS || whole.size() < LEAST_BYTES) return whole;
		std::string shortest = whole;
		for(const std::string& starter : startersIn(rows)) {
			const folding tried(rows, starter);
			if(!tried.isUseful()) continue;
			const std::string shown = tried.text();
			if(shown.size() * 100 < shortest.size() * BETTER_PERCENT) shortest = shown;
		}
		if(shortest.size() * 2 > whole.size()) return whole;
		return shortest;
	}

	// Whether the whole answer stays as it is: it is short, tagged for an edit, or holds text that a marker could be
	// taken for.
	bool isLeft(const std::string& body) {
		return body.size() < LEAST_BYTES || text::contains(body, PIN) || text::contains(body, OPEN)
			|| body.find_first_of(std::string{WORD, NUMBER}) != text::npos;
	}
}

void alikeBlocks::foldIn(ftResult& result, const std::string& stepName) {
	if(stepName == "show" || stepName == "grep") result.body = folded(result.body);
}

void alikeBlocks::explainIn(ftResult& result) {
	if(text::contains(result.body, ALIKE)) result.notes.push_back(ROW_WORDS + toolMentions::advice(WHOLE_WORDS));
}

std::string alikeBlocks::folded(const std::string& body) {
	if(isLeft(body)) return body;
	std::string shown;
	rowList run;
	for(const std::string& line : text::split("\n", text::trimRight(body, "\n"))) {
		std::optional<row> read = rowOf(line);
		const bool goesOn = read && (run.empty() || read->number > run.back().number);
		if(!goesOn) {
			shown += foldedRows(run);
			run.clear();
		}
		if(read) {
			run.push_back(std::move(*read));
		} else {
			shown += line + "\n";
		}
	}
	return shown + foldedRows(run);
}
