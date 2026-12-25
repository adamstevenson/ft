#pragma once
#include "text.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using tableRow = std::vector<std::string_view>;

// The cell at this column, '' for a row that ends before it.
std::string_view cellAt(const tableRow& row, std::size_t column);
// The cell with a space for each line break, for an answer that keeps a line to a row.
std::string onOneLine(std::string_view cell);
// The same with a space for each tab too, for a cell or a column's name between the tabs of a data row.
std::string cellInRow(std::string_view cell);
Strings cellsInRow(const Strings& cells);

// The rows of a CSV, TSV or JSON Lines file, one list of cells at a time after the header.
class tableRows {
public:
	virtual ~tableRows() = default;

	// JSON Lines when the file holds them and no delimiter is given, else delimited text.
	static std::unique_ptr<tableRows> ofFile(const std::string& path, std::optional<char> delimiter = std::nullopt);
	// The column names of a file that may be no table; none when its first line is too long to hold names.
	static Strings possibleHeader(const std::string& path);
	static bool isJsonLines(const std::string& path);
	// The keys in the first lines of a JSON Lines file; none for any other file.
	static Strings firstKeys(const std::string& path);
	// The delimiter a read that is given none sniffs.
	static char delimiterOf(const std::string& path);
	// "comma", "tab" ..., or the character in quotes.
	static std::string delimiterWord(char delimiter);
	// The delimiter a caller names: a word, \t or the character itself.
	static char delimiterNamed(const std::string& name);

	// The column names; none for a file that is no table, and then missingHeader() says why.
	const Strings& header() const { return columns; }
	virtual std::string missingHeader() const { return "empty, no header row"; }
	// Whether a row holds the names of the header again, as files joined end to end do.
	virtual bool repeatsHeader(const tableRow&) const { return false; }
	// The next row's cells, which hold until the next call; false after the last. A blank line is no row.
	virtual bool next(tableRow& row) = 0;
	// The line the last row starts on, for a note that points at it.
	virtual long long line() const = 0;
	// How the rows are written: "comma-separated", "JSON Lines".
	virtual std::string format() const = 0;
	// What the reading left out or could not tell, each said as a note.
	virtual Strings notes() const { return {}; }

protected:
	Strings columns;
};
