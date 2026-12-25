#include "tableColumnField.h"

#include "ftReport.h"
#include "pathGlob.h"
#include "shownPath.h"
#include "tableColumnCall.h"
#include "tableQuery.h"
#include "wording.h"

#include <algorithm>

namespace {
	// Whether each file is a table with this column, but for tables without a header row.
	bool allHaveColumn(const Strings& paths, const std::string& field) {
		bool isFound = false;
		for(const std::string& path : paths) {
			if(tableColumnCall::hasColumn(path, field)) {
				isFound = true;
			} else if(!tableColumnCall::isTableName(path) || !tableRows::possibleHeader(path).empty()) {
				return false;
			}
		}
		return isFound;
	}
}

bool tableColumnField::named(const flagValues& flags, const Strings& paths, const Strings& logFields) {
	const std::string field = flags.text("--field");
	if(field.empty() || flags.has("--where-not") || paths.empty()) return false;
	const bool areTables = std::all_of(paths.begin(), paths.end(),
		[&](const std::string& path) { return tableColumnCall::isTable(path, field); });
	return areTables && (!text::isOneOf(field, logFields) || allHaveColumn(paths, field));
}

tableColumnField::tableColumnField(const countedFiles& given, const flagValues& flags,
	const std::function<void(std::string_view cell)>& take)
	: name(flags.text("--field")) {
	const Strings& paths = given.paths();
	Strings where;
	if(flags.has("--where")) where.push_back(flags.text("--where"));
	source = shownPath::of(paths.back());
	if(paths.size() > 1) source = std::to_string(paths.size()) + " files";
	for(const std::string& path : paths) {
		std::string calledIn;
		if(paths.size() > 1) calledIn = shownPath::of(path);
		readTable(path, calledIn, where, take);
	}
	const std::string caseWords = given.misses().words(pathGlob::caseSelector(given.misses()));
	if(!caseWords.empty()) filesPassedOver.push_back(caseWords);
}

void tableColumnField::readTable(const std::string& path, const std::string& calledIn, const Strings& where,
	const std::function<void(std::string_view cell)>& take) {
	const std::unique_ptr<tableRows> table = tableRows::ofFile(path);
	const Strings& header = table->header();
	if(header.empty()) {
		filesPassedOver.push_back(shownPath::of(path) + ": " + table->missingHeader());
		return;
	}
	const std::size_t column = tableQuery::column(name, header, calledIn);
	name = header[column];
	const tableQuery query(header, where, calledIn);
	const tableQuery::counts counted = query.eachMatch(*table,
		[&](const tableRow& row) {
			const std::string_view written = cellAt(row, column);
			const std::string_view value = text::trimmed(written);
			if(!value.empty() && value.size() < written.size()) spaced++;
			take(value);
		});
	rows += counted.rows;
	matched += counted.matched;
	whereWords = query.words();
	leftOut.insert(leftOut.end(), counted.notes.begin(), counted.notes.end());
	aboutCells.insert(aboutCells.end(), counted.aboutCells.begin(), counted.aboutCells.end());
}

Strings tableColumnField::notes() const {
	Strings all = leftOut;
	all.insert(all.end(), aboutCells.begin(), aboutCells.end());
	all.insert(all.end(), filesPassedOver.begin(), filesPassedOver.end());
	return all;
}

std::string tableColumnField::spacesWords() const {
	if(spaced == 0) return "";
	return quantity::of(spaced, "value", "values") + " stood in spaces, which were left out";
}

int tableColumnField::noResult(const std::string& wanted, const std::string& clause) const {
	std::string sentence = "no " + wanted + " " + described() + clause;
	for(const std::string& words : aboutCells) sentence += "; " + words;
	for(const std::string& words : filesPassedOver) sentence += "; " + words;
	return ftReport::noResult(sentence);
}

std::string tableColumnField::described() const {
	const std::string read = quantity::of(rows, "row", "rows") + " of " + source;
	const std::string shownName = cellInRow(name);
	if(whereWords.empty()) return shownName + " from " + read;
	return shownName + " from " + std::to_string(matched) + " of " + read + whereWords;
}
