#include "iniText.h"

#include "quotedText.h"
#include "regex.h"

#include <algorithm>
#include <limits>
#include <map>

namespace {
	constexpr std::string_view SPACES = " \t";
	const std::string LINE_END = "~\\r\\n|\\n|\\r~";
	const std::string SECTION = "~^\\[([^\\]]*)\\][ \\t]*~";
	const std::string LABEL = "~^[^=\\t;&|^$\\~(){}!\"\\[\\]]+~";
	const std::string OFFSET = "~^\\[[ \\t]*((?:'[^']*'|\"[^\"]*\"|[^'\"\\];])*)\\]~";
	const std::string EQUALS = "~^[ \\t]*=[ \\t]*~";
	const std::string QUOTE_PAIRS = "~'([^']*)'|\"([^\"]*)\"~";
	// Words that name no setting, as PHP reads them as values.
	const std::string RESERVED = "~^(?:on|yes|true|off|no|false|none|null)$~i";
	// The first group is true's.
	const std::string BOOLEAN = "~^(?:(on|yes|true)|off|no|false|none)$~i";
	const std::string AFTER_QUOTE = "~^[ \\t]*(?:;|$)~";

	// The key that name[] = gives its value: one past the highest number used so far, 0 where none was.
	class numberedKeys {
	public:
		std::string next() const { return std::to_string(following.value_or(0)); }

		// PHP takes a key for a number only when that number is written just so.
		void add(const std::string& key) {
			const long long number = text::toInteger(key);
			if(number == std::numeric_limits<long long>::max() || std::to_string(number) != key) return;
			following = std::max(number + 1, following.value_or(number + 1));
		}

	private:
		std::optional<long long> following;
	};

	// name[] = values as the list they are; a map with any other keys stays one.
	Json asList(const Json& map) {
		Json list = Json::list();
		for(const auto& [key, value] : map.fields()) {
			if(key != std::to_string(list.size())) return map;
			list.push(value);
		}
		return list;
	}

	struct writtenValue {
		std::string text;
		bool isQuoted = false;
	};

	// The text that quotes hold. A ${NAME} between single quotes gets the backslash it has between double ones.
	std::string unquoted(std::string_view inner, char quote) {
		std::string text;
		for(std::size_t at = 0; at < inner.size(); at++) {
			const std::string_view rest = inner.substr(at);
			const bool isEscape = text::startsWith(rest, "\\\"") || text::startsWith(rest, "\\\\");
			if(quote == '"' && isEscape) at++;
			if(quote == '\'' && text::startsWith(rest, "${")) text += '\\';
			text += inner[at];
		}
		return text;
	}

	// What follows the =, less a comment: a ; outside quotes starts one.
	writtenValue valueOf(const std::string& written) {
		const std::size_t comment = written.find(';');
		const std::size_t quote = written.find_first_of("\"'");
		if(quote >= comment) return {text::trimRight(written.substr(0, comment), SPACES)};
		if(quote == 0) {
			const std::size_t end = quotedText::closingQuote(written);
			const bool isWhole = end != text::npos && regex::matches(AFTER_QUOTE, written.substr(end + 1));
			if(isWhole) return {unquoted(std::string_view(written).substr(1, end - 1), written[0]), true};
		}
		// PHP joins text and quoted text, or reads nothing. Such a value stays as it is written, a comment with it.
		return {text::trimRight(written, SPACES)};
	}

	class iniReader {
	public:
		// False when the line does not parse.
		bool readLine(std::string line) {
			while(true) {
				const std::size_t indent = text::leadingRun(line, SPACES);
				// PHP takes spaces for the start of a name, and a tab, with the spaces around it, for nothing.
				const bool isIndentInName = indent > 0 && !text::contains(line.substr(0, indent), "\t");
				line.erase(0, indent);
				if(isIndentInName && text::startsWith(line, "[")) return readItem("", line);
				if(line.empty() || line[0] == ';') return true;
				if(const auto opened = regex::first(SECTION, line)) {
					section = (*opened)[1];
					openSection(read[*section]);
					line.erase(0, opened->length());
					continue;
				}
				const std::optional<regex::match> label = regex::first(LABEL, line);
				if(!label) return false;
				line.erase(0, label->length());
				const std::string name = text::trimRight((*label)[0], SPACES);
				if(text::startsWith(line, "[")) return readItem(name, line);
				if(!isIndentInName && regex::matches(RESERVED, name)) return false;
				const std::optional<regex::match> equals = regex::first(EQUALS, line);
				// A name alone sets nothing.
				if(!equals) continue;
				set(place(), name, typed(valueOf(line.substr(equals->length()))));
				return true;
			}
		}

		iniText finished() const {
			Json finished = read;
			for(auto& [name, value] : finished.fields()) {
				if(!value.isObject()) continue;
				for(auto& [key, item] : value.fields()) {
					if(item.isObject()) item = asList(item);
				}
			}
			return {finished, losesValue};
		}

	private:
		Json read = Json::object();
		bool losesValue = false;
		std::optional<std::string> section;
		// Of each list, by its section and name.
		std::map<std::pair<std::optional<std::string>, std::string>, numberedKeys> keysOf;

		// Where a setting on this line goes.
		Json& place() {
			if(section) return read[*section];
			return read;
		}

		// A section opened again starts anew, and one named as a setting takes its place.
		void openSection(Json& found) {
			if(found.size() > 0 || !(found.isNull() || found.isObject())) losesValue = true;
			found = Json::object();
		}

		void set(Json& map, const std::string& key, Json value) {
			if(map.has(key)) losesValue = true;
			map[key] = std::move(value);
		}

		// The [key] = value after a name.
		bool readItem(const std::string& name, std::string line) {
			const std::optional<regex::match> offset = regex::first(OFFSET, line);
			if(!offset) return false;
			line.erase(0, offset->length());
			const std::optional<regex::match> equals = regex::first(EQUALS, line);
			if(!equals) return false;
			Json& list = place()[name];
			numberedKeys& keys = keysOf[{section, name}];
			if(!list.isObject()) {
				if(!list.isNull()) losesValue = true;
				list = Json::object();
				keys = {};
			}
			std::string key = regex::replace(QUOTE_PAIRS, "$1$2", (*offset)[1]);
			if(key.empty()) key = keys.next();
			keys.add(key);
			const writtenValue value = valueOf(line.substr(equals->length()));
			if(section) {
				set(list, key, value.text);
			} else {
				set(list, key, typed(value));
			}
			return true;
		}

		static Json typed(const writtenValue& value) {
			if(value.isQuoted) return value.text;
			const std::optional<regex::match> word = regex::first(BOOLEAN, value.text);
			if(!word) return value.text;
			return !(*word)[1].empty();
		}
	};
}

std::optional<iniText> iniText::read(const std::string& text) {
	iniReader reader;
	// PHP reads up to the first NUL.
	const std::string whole = text.substr(0, text.find('\0'));
	const Strings lines = regex::split(LINE_END, whole);
	const bool isRead = std::all_of(lines.begin(), lines.end(),
		[&](const std::string& line) { return reader.readLine(line); });
	if(!isRead) return std::nullopt;
	return reader.finished();
}
