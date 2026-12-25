#pragma once
#include "tableRows.h"
#include "text.h"

#include <string>
#include <vector>

// A product of two columns named in sum or mean (sum="qty*unit_price"), read as a column of its own appended to the
// header, so a total of line amounts takes one call. Measured: two runs summed qty and unit_price apart and multiplied
// the totals, which is no total of the products.
class tableProducts {
public:
	// The lists are sum and mean as given.
	tableProducts(const Strings& header, const Strings& lists);

	// The header with a name for each product appended.
	const Strings& header() const { return named; }
	// Appends each product's cell to a row of the file: the product when both factors are numbers, else the two cells as
	// written. The cells hold until the next call.
	void extend(tableRow& row);
	// Whether the column is a product that lost digits in the row extended last.
	bool isRounded(std::size_t column) const {
		return column >= fileColumns && products[column - fileColumns].cell.isRounded;
	}

	struct productCell {
		std::string text;
		bool isRounded = false;
	};

private:
	struct product {
		std::size_t left;
		std::size_t right;
		productCell cell;
	};
	Strings named;
	std::size_t fileColumns;
	std::vector<product> products;

	// The factors are columns of the file itself, never an earlier product.
	void addProduct(const std::string& wanted, const Strings& fileHeader);
};
