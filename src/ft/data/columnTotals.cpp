#include "columnTotals.h"

#include "text.h"

#include <cmath>

namespace {
	bool isInteger(std::string_view value, const writtenNumber::reading& read) {
		if(read.how != writtenNumber::form::PLAIN) return std::floor(read.value) == read.value;
		if(value.starts_with('-')) value.remove_prefix(1);
		return text::isDigits(value);
	}
}

void columnTotals::add(std::string_view cell) {
	const std::string_view value = text::trimmed(cell);
	const writtenNumber::reading read = countedReading(value);
	if(read.isNumber()) totals.add(value, read);
}

void columnTotals::addRounded(std::string_view cell) {
	const writtenNumber::reading read = countedReading(text::trimmed(cell));
	if(read.isNumber()) totals.addRounded(read.value);
}

writtenNumber::reading columnTotals::countedReading(std::string_view value) {
	if(value.empty()) return {};
	filled++;
	const writtenNumber::reading read = writtenNumber::of(value);
	if(!read.isNumber()) return read;
	if(isInteger(value, read)) integers++;
	numberForms.add(value, read);
	return read;
}

std::string columnTotals::type() const {
	if(filled == 0) return "empty";
	if(textCount() > 0) return "text";
	if(integers == filled) return "integer";
	return "number";
}

std::string columnTotals::rangeText() const {
	return "min " + totals.leastText() + ", max " + totals.mostText();
}

std::string columnTotals::meanText() const {
	if(totals.count() == 0) return "-";
	return writtenNumber::shown(totals.mean());
}
