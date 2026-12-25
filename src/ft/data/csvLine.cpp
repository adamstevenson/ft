#include "csvLine.h"

#include "encoding.h"

#include <algorithm>
#include <cctype>

namespace {
	std::string_view withoutEnding(std::string_view text) {
		if(text.ends_with("\r\n")) return text.substr(0, text.size() - 2);
		if(text.ends_with('\n') || text.ends_with('\r')) return text.substr(0, text.size() - 1);
		return text;
	}

	// A row of empty fields between tabs is not blank.
	bool isBlank(std::string_view line, char delimiter) {
		return text::trimmed(line).empty() && line.find(delimiter) == std::string_view::npos;
	}

	// Cuts one record into fields, reading on through the stream, when there is one, for a quoted field that its line
	// does not close.
	class recordCutter {
	public:
		recordCutter(std::string_view line, char delimiter, byteStream* stream)
			: delimiter(delimiter), stream(stream) { take(line); }

		// The fields go into the texts the list already has, whose room is used again; how many there are.
		std::size_t cutInto(Strings& fields) {
			std::size_t count = 0;
			bool hasMore = true;
			while(hasMore) {
				if(count == fields.size()) fields.emplace_back();
				fields[count].clear();
				hasMore = readField(fields[count]);
				count++;
			}
			return count;
		}

		// How many lines it took from the stream after its first.
		long long furtherLines() const { return linesTaken; }
		bool endsInQuotes() const { return isUnclosed; }

	private:
		char delimiter;
		byteStream* stream;
		long long linesTaken = 0;
		bool isUnclosed = false;
		std::string_view whole;
		// The line less its ending.
		std::string_view body;
		std::size_t at = 0;

		void take(std::string_view line) {
			whole = line;
			body = withoutEnding(line);
			at = 0;
		}

		// Whether another field follows.
		bool readField(std::string& field) {
			skipToQuote();
			if(at < body.size() && body[at] == csvLine::QUOTE) {
				at++;
				readQuoted(field);
				field += restOfField();
			} else {
				field = withoutEnding(restOfField());
			}
			if(at >= body.size()) return false;
			at++;
			return true;
		}

		// Spaces before an opening quote are no part of the field; before anything else they are.
		void skipToQuote() {
			std::size_t next = at;
			while(next < body.size() && body[next] != delimiter && std::isspace(static_cast<unsigned char>(body[next]))) next++;
			if(next < body.size() && body[next] == csvLine::QUOTE) at = next;
		}

		std::string_view restOfField() {
			const std::size_t start = at;
			at = std::min(body.find(delimiter, at), body.size());
			return body.substr(start, at - start);
		}

		void readQuoted(std::string& field) {
			while(true) {
				const std::size_t quote = body.find(csvLine::QUOTE, at);
				if(quote == std::string_view::npos) {
					field += whole.substr(at);
					at = body.size();
					std::string_view line;
					if(stream == nullptr || !stream->nextLine(line)) {
						isUnclosed = true;
						return;
					}
					linesTaken++;
					take(line);
					continue;
				}
				const bool isDoubled = quote + 1 < body.size() && body[quote + 1] == csvLine::QUOTE;
				if(!isDoubled) {
					field += body.substr(at, quote - at);
					at = quote + 1;
					return;
				}
				field += body.substr(at, quote + 1 - at);
				at = quote + 2;
			}
		}
	};
}

Strings csvLine::fields(std::string_view line, char delimiter) {
	Strings fields;
	recordCutter(encoding::withoutMark(line), delimiter, nullptr).cutInto(fields);
	return fields;
}

bool csvReader::next(std::vector<std::string_view>& fields) {
	fields.clear();
	std::string_view line;
	if(!stream.nextLine(line)) return false;
	linesRead++;
	recordLine = linesRead;
	// Files joined end to end have a mark at the start of each.
	line = encoding::withoutMark(line);
	if(isBlank(line, delimiter)) return true;
	if(line.find(csvLine::QUOTE) != std::string_view::npos) {
		recordCutter cutter(line, delimiter, &stream);
		const std::size_t count = cutter.cutInto(unquoted);
		linesRead += cutter.furtherLines();
		if(cutter.endsInQuotes()) unclosed = recordLine;
		fields.assign(unquoted.begin(), unquoted.begin() + static_cast<std::ptrdiff_t>(count));
		return true;
	}
	std::string_view left = withoutEnding(line);
	std::size_t end = left.find(delimiter);
	while(end != std::string_view::npos) {
		fields.push_back(withoutEnding(left.substr(0, end)));
		left.remove_prefix(end + 1);
		end = left.find(delimiter);
	}
	fields.push_back(withoutEnding(left));
	return true;
}
