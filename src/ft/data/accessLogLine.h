#pragma once
#include "text.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The fields of one access-log line.
struct accessLogFields {
	// In the order of accessLogLine::FIELDS.
	enum place { IP, USER, TIME, METHOD, TARGET, PATH, QUERY, PROTOCOL,
		STATUS, BYTES, REFERRER, AGENT, DURATION, FIELD_COUNT };

	std::array<std::string_view, FIELD_COUNT> texts;
	// Nothing for a line that has no duration.
	std::optional<double> milliseconds;

	bool has(place field) const { return field != DURATION || milliseconds.has_value(); }
	std::string text(place field) const;
	// Of status, bytes or duration.
	double number(place field) const;
};

// One line of a web server's access log read as named fields, so a count names the field it means instead of a
// regex picking it out: measured, a regex for " 5\d\d " also matched a response size of 512. Reads the Common Log
// Format and the Combined one (nginx's and Apache's defaults), and a duration token after them: 201ms, 1.5s, or
// seconds with a decimal point (nginx's $request_time), with or without a name= before it. A bare integer is no
// duration, since its unit cannot be told.
class accessLogLine {
public:
	inline static const Strings FIELDS = {"ip", "user", "time", "method", "target", "path", "query", "protocol",
		"status", "bytes",
		"referrer", "agent", "duration"};
	inline static const Strings NUMERIC_FIELDS = {"status", "bytes", "duration"};

	// Where a field lies in its line, in byte offsets; end is just past it.
	struct span {
		std::string field;
		std::size_t start;
		std::size_t end;
	};

	// FIELD_COUNT for a name no field has.
	static accessLogFields::place placeOf(const std::string& field);
	// nullptr when the line is no access-log line. status and bytes are whole numbers (a bytes of - is 0). What it
	// points at holds until the next line is read.
	static const accessLogFields* fieldsOf(std::string_view line);
	// None for a line that is no access-log line.
	static std::vector<span> fieldSpans(std::string_view line);
	// The field that holds the byte at this offset, '' when it falls between fields.
	static std::string fieldAt(const std::vector<span>& spans, std::size_t offset);
};
