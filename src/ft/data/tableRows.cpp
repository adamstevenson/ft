#include "tableRows.h"

#include "compression.h"
#include "csvLine.h"
#include "decodedStream.h"
#include "encoding.h"
#include "fail.h"
#include "json.h"
#include "jsonShape.h"
#include "numbers.h"
#include "regex.h"
#include "wording.h"

#include <algorithm>

namespace {
	const orderedMap<char, std::string> DELIMITERS = {{',', "comma"}, {'\t', "tab"}, {';', "semicolon"}, {'|', "pipe"}};
	const std::string TSV_NAME = std::string("~\\.tsv") + compression::SUFFIX_PATTERN + "?$~i";
	const std::string JSON_LINES_NAME = std::string("~\\.(jsonl|ndjson)") + compression::SUFFIX_PATTERN + "?$~i";
	constexpr std::size_t SNIFF_LINES = 20;
	constexpr std::size_t SNIFF_BYTES = 1048576;
	constexpr std::size_t LONGEST_HEADER = 65536;

	// The first non-blank lines, to tell the file's form from. One that the sniffed bytes end in is left out, unless it is
	// the only one.
	Strings sniffedLines(const std::string& path) {
		const std::string top = decodedStream::open(path)->read(SNIFF_BYTES);
		Strings lines;
		std::size_t at = 0;
		while(lines.size() < SNIFF_LINES && at < top.size()) {
			const std::size_t newline = top.find('\n', at);
			const bool mayBeCut = newline == text::npos && top.size() == SNIFF_BYTES;
			if(mayBeCut && !lines.empty()) break;
			const std::size_t end = std::min(newline, top.size() - 1) + 1;
			const std::string line = top.substr(at, end - at);
			if(!text::trimmed(encoding::withoutMark(line)).empty()) lines.push_back(line);
			at = end;
		}
		return lines;
	}

	// How many lines split into as many fields as the first, then that field count; a delimiter that splits nothing
	// scores nothing.
	std::pair<long long, std::size_t> consistency(const Strings& lines, char delimiter) {
		if(lines.empty()) return {0, 0};
		const std::size_t fields = csvLine::fields(lines[0], delimiter).size();
		if(fields < 2) return {0, 0};
		long long agreeing = 0;
		for(const std::string& line : lines) {
			if(csvLine::fields(line, delimiter).size() == fields) agreeing++;
		}
		return {agreeing, fields};
	}

	char sniffedDelimiter(const std::string& path, const Strings& lines) {
		if(regex::matches(TSV_NAME, path)) return '\t';
		char best = ',';
		std::pair<long long, std::size_t> bestScore = {0, 0};
		for(const auto& [candidate, word] : DELIMITERS) {
			const std::pair<long long, std::size_t> score = consistency(lines, candidate);
			if(score <= bestScore) continue;
			best = candidate;
			bestScore = score;
		}
		return best;
	}

	// A CSV or TSV file's rows: the first that is not blank is the header, a blank name in it becoming "column N".
	class delimitedRows : public tableRows {
	public:
		delimitedRows(const std::string& path, char delimiter)
			: path(path), delimiter(delimiter), stream(decodedStream::open(path)), reader(*stream, delimiter) {
			tableRow names;
			while(reader.next(names) && names.empty()) {}
			decodedStream::requireWhole(*stream, path);
			for(const std::string_view name : names) {
				writtenNames.push_back(text::trim(name));
				columns.push_back(writtenNames.back());
				if(columns.back().empty()) columns.back() = "column " + std::to_string(columns.size());
			}
			hasNames = !text::join("", writtenNames).empty();
		}

		bool next(tableRow& row) override {
			do {
				if(!reader.next(row)) {
					decodedStream::requireWhole(*stream, path);
					return false;
				}
			} while(row.empty());
			return true;
		}

		bool repeatsHeader(const tableRow& row) const override {
			return hasNames && std::equal(row.begin(), row.end(), writtenNames.begin(), writtenNames.end(),
				[](std::string_view cell, const std::string& name) { return text::trimmed(cell) == name; });
		}

		long long line() const override {
			return reader.line();
		}

		std::string format() const override {
			return delimiterWord(delimiter) + "-separated";
		}

		Strings notes() const override {
			if(reader.unclosedLine() == 0) return {};
			return {"a quote in the row of line " + std::to_string(reader.unclosedLine())
				+ " is never closed, so the rest of the file was read as one cell"};
		}

	private:
		std::string path;
		char delimiter;
		std::unique_ptr<byteStream> stream;
		csvReader reader;
		// The header as the file has it, a blank name blank.
		Strings writtenNames;
		bool hasNames;
	};

	// A JSON Lines file read as a table: a row per line's object, a column per key in the order the keys first appear, an
	// empty cell where an object lacks the key. A line that holds no object is left out and counted.
	class jsonLinesRows : public tableRows {
	public:
		// Whether the file holds JSON Lines: its name says so, or its first non-blank line is an object and so are most of
		// the lines after it, a stray broken line among them.
		static bool holds(const std::string& path, const Strings& firstLines) {
			if(regex::matches(JSON_LINES_NAME, path)) return true;
			if(firstLines.empty() || !objectIn(firstLines[0])) return false;
			std::size_t objects = 0;
			for(const std::string& line : firstLines) {
				if(objectIn(line)) objects++;
			}
			return objects * 2 > firstLines.size();
		}

		static Strings keysOf(const Strings& lines) {
			orderedMap<std::string, bool> keys;
			for(const std::string& line : lines) {
				const std::optional<Json> object = objectIn(line);
				if(!object) continue;
				for(const auto& [key, value] : object->fields()) keys[key] = true;
			}
			return keys.keys();
		}

		// The keys are read in a first pass over the file, the rows in a second.
		explicit jsonLinesRows(const std::string& path) : path(path), stream(decodedStream::open(path)) {
			std::string_view line;
			while(stream->nextLine(line)) {
				if(!text::trimmed(line).empty()) isEmpty = false;
				const std::optional<Json> object = objectIn(line);
				if(!object) continue;
				for(const auto& [key, value] : object->fields()) {
					const std::size_t next = columnOf.size();
					if(!columnOf.has(key)) columnOf[key] = next;
				}
			}
			decodedStream::requireWhole(*stream, path);
			columns = columnOf.keys();
			cells.resize(columns.size());
			stream = decodedStream::open(path);
		}

		bool next(tableRow& row) override {
			std::string_view line;
			while(stream->nextLine(line)) {
				lineNumber++;
				if(text::trimmed(line).empty()) continue;
				const std::optional<Json> object = objectIn(line);
				if(object) {
					fill(*object, row);
					return true;
				}
				unreadable++;
				if(firstUnreadable == 0) firstUnreadable = lineNumber;
			}
			return false;
		}

		long long line() const override {
			return lineNumber;
		}

		std::string format() const override {
			return "JSON Lines";
		}

		std::string missingHeader() const override {
			if(isEmpty) return tableRows::missingHeader();
			return "no line holds a JSON object with a key, so there are no columns";
		}

		Strings notes() const override {
			if(unreadable == 0) return {};
			return {quantity::of(unreadable, "line holds", "lines hold")
				+ " no JSON object (first: line " + std::to_string(firstUnreadable)
				+ "); left out of the counts"};
		}

	private:
		std::string path;
		std::unique_ptr<byteStream> stream;
		bool isEmpty = true;
		long long lineNumber = 0;
		orderedMap<std::string, std::size_t> columnOf;
		// The texts the last row's cells are views of, and the columns of those that hold one.
		Strings cells;
		std::vector<std::size_t> filledColumns;
		long long unreadable = 0;
		long long firstUnreadable = 0;

		static std::optional<Json> objectIn(std::string_view line) {
			Json::Parsed parsed = Json::parseAsWritten(encoding::withoutMark(line), Json::ANY_DEPTH);
			if(!parsed.value.isObject()) return std::nullopt;
			return std::move(parsed.value);
		}

		void fill(const Json& object, tableRow& row) {
			for(const std::size_t column : filledColumns) cells[column].clear();
			filledColumns.clear();
			for(const auto& [key, value] : object.fields()) {
				const std::size_t* column = columnOf.find(key);
				// A key the first pass did not meet: the file grew meanwhile.
				if(column == nullptr) continue;
				cells[*column] = cellOf(value);
				filledColumns.push_back(*column);
			}
			row.assign(cells.begin(), cells.end());
		}

		// A string as itself, a number as written, anything else as compact JSON (true, [1,2]);
		// null, as a missing key, as ''.
		static std::string cellOf(const Json& value) {
			if(value.isNull()) return "";
			if(value.isText()) return value.text();
			if(value.isReal()) return numbers::exact(value.real());
			return jsonShape::encoded(value);
		}
	};
}

std::string_view cellAt(const tableRow& row, std::size_t column) {
	if(column >= row.size()) return "";
	return row[column];
}

std::string onOneLine(std::string_view cell) {
	std::string line(cell);
	std::replace_if(line.begin(), line.end(), [](char character) { return character == '\r' || character == '\n'; }, ' ');
	return line;
}

std::string cellInRow(std::string_view cell) {
	std::string shown = onOneLine(cell);
	std::replace(shown.begin(), shown.end(), '\t', ' ');
	return shown;
}

Strings cellsInRow(const Strings& cells) {
	Strings shown;
	std::transform(cells.begin(), cells.end(), std::back_inserter(shown), cellInRow);
	return shown;
}

std::unique_ptr<tableRows> tableRows::ofFile(const std::string& path, std::optional<char> delimiter) {
	if(delimiter) return std::make_unique<delimitedRows>(path, *delimiter);
	const Strings lines = sniffedLines(path);
	if(jsonLinesRows::holds(path, lines)) return std::make_unique<jsonLinesRows>(path);
	return std::make_unique<delimitedRows>(path, sniffedDelimiter(path, lines));
}

Strings tableRows::possibleHeader(const std::string& path) {
	const Strings lines = sniffedLines(path);
	if(lines.empty() || lines[0].size() > LONGEST_HEADER) return {};
	return ofFile(path)->header();
}

bool tableRows::isJsonLines(const std::string& path) {
	return jsonLinesRows::holds(path, sniffedLines(path));
}

Strings tableRows::firstKeys(const std::string& path) {
	const Strings lines = sniffedLines(path);
	if(!jsonLinesRows::holds(path, lines)) return {};
	return jsonLinesRows::keysOf(lines);
}

char tableRows::delimiterOf(const std::string& path) {
	return sniffedDelimiter(path, sniffedLines(path));
}

std::string tableRows::delimiterWord(char delimiter) {
	return DELIMITERS.get(delimiter, std::string("'") + delimiter + "'");
}

char tableRows::delimiterNamed(const std::string& name) {
	for(const auto& [delimiter, word] : DELIMITERS) {
		if(text::lower(name) == word) return delimiter;
	}
	if(name == "\\t") return '\t';
	if(name.size() == 1) return name[0];
	fail("--delimiter takes comma, tab, semicolon, pipe or one character, not '" + name + "'");
}
