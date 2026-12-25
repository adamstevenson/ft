#pragma once
#include "byteStream.h"
#include "text.h"

#include <string>
#include <string_view>
#include <vector>

// Delimited text as RFC 4180 writes it: a field in double quotes may hold the delimiter and line breaks, a
// quote inside it doubled. There is no escape character.
class csvLine {
public:
	static constexpr char QUOTE = '"';

	// The fields of one line already read, its line ending and a byte order mark before it left out; one empty field for
	// a blank line.
	static Strings fields(std::string_view line, char delimiter);
};

// The records of a stream, one at a time.
class csvReader {
public:
	csvReader(byteStream& stream, char delimiter) : stream(stream), delimiter(delimiter) {}

	// The next record's fields, none for a blank line or one of only spaces; false after the last. A quoted field may
	// run on over several lines. The views hold until the next call.
	bool next(std::vector<std::string_view>& fields);
	// The line the last record starts on.
	long long line() const { return recordLine; }
	// The line of the record whose last quoted field the stream ended in; 0 when every quote was closed.
	long long unclosedLine() const { return unclosed; }

private:
	byteStream& stream;
	char delimiter;
	// The fields of a record that holds a quote, which are not always a run of its bytes.
	Strings unquoted;
	long long recordLine = 0;
	long long linesRead = 0;
	long long unclosed = 0;
};
