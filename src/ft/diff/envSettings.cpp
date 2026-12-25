#include "envSettings.h"

#include "encoding.h"
#include "quotedText.h"
#include "regex.h"

namespace {
	const std::string ASSIGNMENT = "~^(?:export[ \\t]+)?([A-Za-z_][\\w.-]*)[ \\t]*=(.*)$~";
	// A # right after the = belongs to the value, as in COLOR=#fff.
	const std::string COMMENT = "~[ \\t]#.*$~";
	// What may follow a closing quote: space, then perhaps a comment.
	const std::string AFTER_QUOTE = "~^(?:[ \\t]+#.*)?[ \\t]*$~";
	constexpr char NO_QUOTE = '\0';

	// The characters that a backslash gives another meaning.
	std::string_view escapedWithin(char quote) {
		if(quote == '"') return "\"\\$`nrt";
		if(quote == '\'') return "";
		return "$`";
	}

	// The characters that need a backslash to mean the same in double quotes.
	std::string_view literalWithin(char quote) {
		if(quote == '\'') return "\"\\$`";
		return "\"\\";
	}

	std::string inDoubleQuotes(std::string_view inner, char quote) {
		const std::string_view escaped = escapedWithin(quote);
		const std::string_view literal = literalWithin(quote);
		std::string written = "\"";
		for(std::size_t at = 0; at < inner.size(); at++) {
			const bool isBackslash = inner[at] == '\\' && at + 1 < inner.size();
			if(isBackslash && text::contains(escaped, inner.substr(at + 1, 1))) {
				written += inner.substr(at, 2);
				at++;
				continue;
			}
			if(text::contains(literal, inner.substr(at, 1))) written += '\\';
			written += inner[at];
		}
		return written + '"';
	}

	// The value of an assignment; nothing for a quote left open or text after a closing one.
	std::optional<std::string> valueOf(const std::string& behindEquals) {
		const std::string written = text::trim(behindEquals);
		const bool isQuoted = text::startsWith(written, "\"") || text::startsWith(written, "'");
		if(!isQuoted) return inDoubleQuotes(text::trim(regex::replace(COMMENT, "", behindEquals)), NO_QUOTE);
		const std::size_t end = quotedText::closingQuote(written);
		if(end == text::npos || !regex::matches(AFTER_QUOTE, written.substr(end + 1))) return std::nullopt;
		return inDoubleQuotes(std::string_view(written).substr(1, end - 1), written[0]);
	}
}

std::optional<envSettings> envSettings::of(const std::string& text) {
	const std::string whole = text::replace("\r\n", "\n", encoding::withoutMark(text));
	envSettings settings;
	for(const std::string& written : text::split("\n", whole)) {
		const std::string line = text::trim(written);
		if(line.empty() || line[0] == '#') continue;
		const std::optional<regex::match> found = regex::first(ASSIGNMENT, line);
		if(!found) return std::nullopt;
		const std::string& key = (*found)[1];
		const std::optional<std::string> value = valueOf((*found)[2]);
		if(!value) return std::nullopt;
		if(settings.values.has(key)) settings.repeatsKey = true;
		settings.values[key] = *value;
	}
	return settings;
}
