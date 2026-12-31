#include "embeddedMatches.h"

#include "patternLiteral.h"
#include "regex.h"
#include "regexTools.h"
#include "wholeWord.h"
#include "wording.h"

namespace {
	// An id: word characters and dashes, with a digit, a dash or an underscore among them.
	const std::string IDENTIFIER = "~^[\\w-]*[\\d_-][\\w-]*$~";
	constexpr std::size_t LEAST_LENGTH = 3;
}

embeddedMatches::embeddedMatches(const std::string& pattern, const std::string& modifiers, bool fixed) {
	const bool isPlain = fixed || patternLiteral::isPlain(pattern);
	if(!isPlain || pattern.size() < LEAST_LENGTH || !regex::matches(IDENTIFIER, pattern)) return;
	literal = pattern;
	std::string fold;
	if(text::contains(modifiers, "i")) fold = "i";
	const std::string quoted = regex::quoted(pattern);
	whole = regexTools::delimit(wholeWord::pattern(quoted), fold);
	around = regexTools::delimit(wholeWord::CHARACTER + "*" + quoted + wholeWord::CHARACTER + "*", fold);
}

void embeddedMatches::add(std::string_view line, const linePlace& place) {
	matched++;
	if(regex::matches(whole, line)) return;
	embedded++;
	if(embedded > 1) return;
	word = literal;
	const std::optional<regex::match> found = regex::first(around, line);
	if(found) word = (*found)[0];
	examplePlace = keptPlace(place);
}

void embeddedMatches::join(const embeddedMatches& later, long long linesBefore) {
	if(embedded == 0 && later.embedded > 0) {
		word = later.word;
		examplePlace = later.examplePlace.after(linesBefore);
	}
	matched += later.matched;
	embedded += later.embedded;
}

std::string embeddedMatches::exampleKey() const {
	if(embedded == 0) return "";
	return examplePlace.text();
}

std::string embeddedMatches::words(const std::string& where, const std::string& remedy) const {
	if(!matters()) return "";
	std::string verb = "are";
	if(embedded == 1) verb = "is";
	return std::to_string(embedded) + " of " + quantity::of(matched, "match", "matches") + " " + verb
		+ " inside a longer word (" + word + ", "
		+ where + "); " + remedy + " keeps whole words only";
}

std::string embeddedMatches::wholeWordPattern() const {
	// Beside a dash \b asks for a word character, where a whole word has none.
	std::string start = "\\b";
	std::string end = "\\b";
	if(literal.starts_with('-')) start = "(?<!\\w)";
	if(literal.ends_with('-')) end = "(?!\\w)";
	return "pattern=\"" + start + literal + end + "\"";
}
