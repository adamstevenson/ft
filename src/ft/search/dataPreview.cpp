#include "dataPreview.h"

#include "files.h"
#include "json.h"
#include "orderedMap.h"
#include "regex.h"
#include "shownPath.h"
#include "tableRows.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <vector>

namespace {
	constexpr long long LARGEST_WHOLE_DATA = 262144;
	constexpr long long LARGEST_WHOLE = 2097152;
	// The fewest lines of JSON, and rows of a table, that get the note on counting.
	constexpr long long SHORTEST_JSON = 40;
	constexpr long long SHORTEST_TABLE = 12;
	// The most record keys one note lists.
	constexpr std::size_t SHOWN_KEYS = 6;

	long long largestWhole(const std::string& kind) {
		if(kind.empty()) return LARGEST_WHOLE;
		return LARGEST_WHOLE_DATA;
	}

	// "; in all of it ft_grep finds lines and ft_tally counts values", '' when the tools that read it are off.
	std::string readerWords(const std::string& kind) {
		if(kind == "JSON") return toolMentions::advice("; ft_json gives its shape and reads one path of it");
		if(kind == "CSV" || kind == "TSV") {
			return toolMentions::advice("; ft_table reads all of it: columns, counts, where filters and sums");
		}
		Strings readers = {"ft_grep finds lines", "ft_tally counts values"};
		if(kind == "JSONL") readers = {"ft_grep finds records", "ft_tally counts a field"};
		return toolMentions::advice("; in all of it ", " and ", readers);
	}

	bool holdsRecords(const Json& value) {
		return value.isList() && value.size() > 0 && value.at(0).isContainer();
	}

	void collectRecords(const Json& document, orderedMap<std::string, long long>& records) {
		struct branch {
			const Json* value;
			// Of a field, else null.
			const std::string* key = nullptr;
		};
		// Those still to look at, the next one last.
		std::vector<branch> ahead = {{&document}};
		while(!ahead.empty()) {
			const auto [value, key] = ahead.back();
			ahead.pop_back();
			if(key != nullptr && holdsRecords(*value)) records[*key] += static_cast<long long>(value->size());
			const std::ptrdiff_t others = std::ssize(ahead);
			for(const Json& item : value->items()) {
				if(item.isContainer()) ahead.push_back({&item});
			}
			for(const auto& [name, field] : value->fields()) {
				if(field.isContainer()) ahead.push_back({&field, &name});
			}
			std::reverse(ahead.begin() + others, ahead.end());
		}
	}

	// "catalog.json: 687 lines of JSON; ft_json path="..<key>[*]" where=... counts ...; arrays of records here: albums (4
	// objects), photos (36 objects), ...", '' for invalid JSON. The keys are listed, not chosen: which array a
	// question counts is the caller's to say, and a key picked for it would steer the count to the wrong records.
	std::string jsonWords(const std::string& path, const std::string& content, long long lineCount) {
		const Json document = Json::parse(content).value;
		if(!document.isContainer()) return "";
		// Key => the objects in all its arrays of objects, in the order the document first holds each key.
		orderedMap<std::string, long long> records;
		collectRecords(document, records);
		const std::string words = shownPath::of(path) + ": " + quantity::of(lineCount, "line", "lines") + " of JSON"
			+ toolMentions::advice("; ft_json path=\"..<key>[*]\" where=\"<field>>=N\" counts the values that match in one"
				" call, ..<key> reaching every <key> array at any depth")
			+ "; a count taken by reading the lines is how answers go wrong";
		if(records.empty()) return words;
		Strings listed;
		for(const auto& [key, objects] : records) {
			if(listed.size() < SHOWN_KEYS) listed.push_back(key + " (" + quantity::of(objects, "object", "objects") + ")");
		}
		return words + "; arrays of records here: " + text::join(", ", listed);
	}

	// Numbers that name or class something, which nobody adds up: order_id, orderId, http_status, zip.
	bool isLabelColumn(const std::string& column) {
		return regex::matches("~(?i:(?:^|[\\W_])(?:id|code|status|year|zip|port|phone)s?$)|[a-z]I[dD]$~", text::trim(column));
	}

	// "sum="qty*unit_price"": a sum over the columns that hold a number in this row.
	std::string sumExample(const Strings& columns, const tableRow& row) {
		Strings numeric;
		const std::size_t columnCount = columns.size();
		for(std::size_t index = 0; index < columnCount; index++) {
			const std::string& column = columns[index];
			if(!isLabelColumn(column) && text::isNumeric(text::trim(cellAt(row, index)))) numeric.push_back(column);
		}
		if(numeric.empty()) return "sum=";
		if(numeric.size() == 1) return "sum=" + numeric[0];
		return "sum=\"" + numeric[0] + "*" + numeric[1] + "\"";
	}

	// "prints.tsv: 40 rows, columns order_id, album, qty, unit_price, status; ft_table ... sum="qty*unit_price" ...".
	// Measured: a file joined from three exports was said to have 402 rows, two of them the header again, and Sonnet 5
	// reported that number.
	std::string tableWords(const std::string& path, char delimiter) {
		const std::unique_ptr<tableRows> table = tableRows::ofFile(path, delimiter);
		std::string sum = "sum=";
		long long rows = 0;
		long long headers = 0;
		tableRow row;
		while(table->next(row)) {
			if(table->repeatsHeader(row)) {
				headers++;
				continue;
			}
			if(rows == 0) sum = sumExample(table->header(), row);
			rows++;
		}
		std::string counted = quantity::of(rows, "row", "rows");
		if(headers > 0) {
			counted += " (not counting " + quantity::of(headers, "line that repeats", "lines that repeat") + " the header)";
		}
		return shownPath::of(path) + ": " + counted + ", columns " + text::join(", ", cellsInRow(table->header()))
			+ toolMentions::advice("; ft_table where=, by= and " + sum + " count, filter, group and total them in one call")
			+ "; a total taken by reading the rows is how answers go wrong";
	}
}

bool dataPreview::applies(const std::string& path, long long size) {
	return size > largestWhole(kind(path));
}

std::string dataPreview::note(const std::string& path, long long size, long long shownLines, long long width) {
	const std::string fileKind = kind(path);
	std::string file = "file";
	if(!fileKind.empty()) file = fileKind + " file";
	std::string cut;
	if(width > 0) cut = ", each cut to " + std::to_string(width) + " bytes";
	return "this " + file + " is " + byteSize::exact(size) + ", over the " + byteSize::label(largestWhole(fileKind))
		+ " a read with no range prints whole, so this is the head: " + quantity::of(shownLines, "line", "lines") + cut
		+ readerWords(fileKind) + "; start/end reads more lines";
}

std::string dataPreview::cutLinesNote(long long cutLines) {
	if(cutLines == 0) return "";
	return quantity::of(cutLines, "line", "lines") + " over " + byteSize::label(LONGEST_LINE) + " cut to the first "
		+ std::to_string(LINE_CLIP) + " bytes; bytes=\"A-B\" reads those bytes of the file, clip=0 the lines whole";
}

std::string dataPreview::kind(const std::string& path) {
	const std::string extension = text::upper(files::extensionOf(path));
	if(extension == "NDJSON") return "JSONL";
	if(text::isOneOf(extension, {"CSV", "TSV", "JSON", "JSONL"})) return extension;
	return "";
}

std::string countByEye::note(const std::string& path, const std::string& content, long long lineCount) {
	const std::string kind = dataPreview::kind(path);
	if(kind == "JSON" && lineCount >= SHORTEST_JSON) return jsonWords(path, content, lineCount);
	if(lineCount <= SHORTEST_TABLE) return "";
	if(kind == "CSV") return tableWords(path, ',');
	if(kind == "TSV") return tableWords(path, '\t');
	return "";
}
