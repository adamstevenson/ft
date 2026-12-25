#include "tableProducts.h"

#include "nameGlobs.h"
#include "numbers.h"
#include "regex.h"
#include "tableQuery.h"
#include "writtenNumber.h"

namespace {
	const std::string PRODUCT = "~^\\s*([^*]+?)\\s*\\*\\s*([^*]+?)\\s*$~";

	tableProducts::productCell cellOf(const std::string& left, const std::string& right) {
		const writtenNumber::reading first = writtenNumber::of(left);
		const writtenNumber::reading second = writtenNumber::of(right);
		if(left.empty() || right.empty()) return {};
		if(!first.isNumber() || !second.isNumber()) return {left + "*" + right};
		const std::optional<exactDecimal> factor = writtenNumber::exact(left, first.how);
		const std::optional<exactDecimal> otherFactor = writtenNumber::exact(right, second.how);
		if(factor && otherFactor) {
			if(const std::optional<exactDecimal> product = factor->times(*otherFactor)) return {product->text()};
		}
		return {numbers::exact(first.value * second.value), true};
	}

	bool isColumnNumber(const std::string& factor, const Strings& header) {
		return text::isDigits(factor) && !text::isOneOf(factor, header);
	}
}

tableProducts::tableProducts(const Strings& header, const Strings& lists) : named(header), fileColumns(header.size()) {
	for(const std::string& list : lists) {
		for(const std::string& wanted : nameGlobs::parse(list)) addProduct(wanted, header);
	}
}

void tableProducts::extend(tableRow& row) {
	if(products.empty()) return;
	row.resize(fileColumns);
	for(product& product : products) {
		product.cell = cellOf(text::trim(cellAt(row, product.left)), text::trim(cellAt(row, product.right)));
		row.push_back(product.cell.text);
	}
}

void tableProducts::addProduct(const std::string& wanted, const Strings& fileHeader) {
	const std::optional<regex::match> found = regex::first(PRODUCT, wanted);
	if(!found || text::isOneOf(wanted, named)) return;
	const std::string first = (*found)[1];
	const std::string second = (*found)[2];
	// In price*2 the 2 is meant as a factor and not as the second column.
	if(isColumnNumber(first, fileHeader) != isColumnNumber(second, fileHeader)) return;
	const std::optional<std::size_t> left = tableQuery::columnIn(fileHeader, first);
	const std::optional<std::size_t> right = tableQuery::columnIn(fileHeader, second);
	if(!left || !right) return;
	named.push_back(wanted);
	products.push_back({*left, *right, {}});
}
