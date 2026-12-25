#include "tableQuery.h"

#include "fail.h"
#include "nameGlobs.h"
#include "wording.h"

#include <algorithm>

tableQuery::tableQuery(const Strings& header, const Strings& conditionLines, const std::string& file)
	: header(header) {
	const auto isColumn = [&](const std::string& name) { return columnIn(header, name).has_value(); };
	for(const std::string& line : conditionLines) {
		for(const std::string& condition : whereGrammar::conditionsIn(line, isColumn)) texts.push_back(condition);
	}
	for(const std::string& text : texts) {
		const whereGrammar::condition condition = whereGrammar::parsed(text, "column");
		tests.push_back({column(condition.name, header, file), condition});
	}
}

std::string tableQuery::words() const {
	if(texts.empty()) return "";
	return " (where " + text::join(", ", texts) + ")";
}

tableQuery::counts tableQuery::eachMatch(tableRows& rows, const std::function<void(tableRow&)>& take) const {
	counts counted;
	std::vector<notedCells> noted(tests.size());
	tableRow row;
	while(rows.next(row)) {
		if(rows.repeatsHeader(row)) {
			counted.headers++;
			if(counted.firstHeader == 0) counted.firstHeader = rows.line();
			continue;
		}
		counted.rows++;
		if(row.size() != header.size()) {
			counted.ragged++;
			if(counted.firstRagged == 0) counted.firstRagged = counted.rows;
		}
		if(!passes(row, noted)) continue;
		counted.matched++;
		take(row);
	}
	counted.notes = rows.notes();
	if(counted.headers > 0) {
		counted.notes.push_back(quantity::of(counted.headers, "row repeats", "rows repeat") + " the header (first: line "
			+ std::to_string(counted.firstHeader) + "); left out of the counts");
	}
	std::size_t index = 0;
	for(const notedCells& cells : noted) {
		for(const std::string& words : cells.words(texts[index], tests[index].condition, "cell", "cells")) {
			counted.aboutCells.push_back(words);
		}
		index++;
	}
	return counted;
}

bool tableQuery::passes(const tableRow& row, std::vector<notedCells>& noted) const {
	auto cells = noted.begin();
	return std::all_of(tests.begin(), tests.end(), [&](const test& test) {
		const std::string_view cell = text::trimmed(cellAt(row, test.column));
		return (cells++)->passes(cell, test.condition);
	});
}

std::optional<std::size_t> tableQuery::columnIn(const Strings& header, const std::string& wanted) {
	const auto placeOf = [&](const auto& isWanted) -> std::optional<std::size_t> {
		const auto found = std::find_if(header.begin(), header.end(), isWanted);
		if(found == header.end()) return std::nullopt;
		return static_cast<std::size_t>(found - header.begin());
	};
	const std::optional<std::size_t> exact = placeOf([&](const std::string& name) { return name == wanted; });
	if(exact) return exact;
	if(text::isDigits(wanted)) {
		const std::size_t number = static_cast<std::size_t>(text::toInteger(wanted));
		if(number >= 1 && number <= header.size()) return number - 1;
	}
	return placeOf([&](const std::string& name) { return text::lower(name) == text::lower(wanted); });
}

std::size_t tableQuery::column(const std::string& wanted, const Strings& header, const std::string& file) {
	const std::optional<std::size_t> index = columnIn(header, wanted);
	if(index) return *index;
	std::string subject;
	if(!file.empty()) subject = file + ": ";
	fail(subject + "no column '" + wanted + "'; the columns: " + text::join(", ", cellsInRow(header)));
}

Columns tableQuery::columnsNamed(const std::string& list, const Strings& header) {
	Columns columns;
	for(const std::string& wanted : nameGlobs::parse(list)) columns.push_back(column(wanted, header));
	return columns;
}
