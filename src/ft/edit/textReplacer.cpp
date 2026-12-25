#include "textReplacer.h"

#include "encoding.h"
#include "fail.h"
#include "leadingMark.h"
#include "legacyCharset.h"
#include "nameExpander.h"
#include "regexTools.h"
#include "shownPath.h"

#include <algorithm>

namespace {
	const std::string CARRIAGE_RETURN = "~\\r|(?<!\\\\)(?:\\\\\\\\)*\\\\(?:r|x0?d|x\\{0*d\\}|015)~i";
	// \A and \G, a lookbehind, a change of modifiers that can take m away, and a (*VERB). A named group is taken for a
	// lookbehind, which costs time only.
	const std::string SEES_TEXT_START = "~\\\\[AG]|\\(\\?<|\\(\\?\\w*[-^]|\\(\\*~";
}

void textReplacer::useFor(const std::string& path, const flagValues& flags) {
	expanded = nameExpander::apply(givenReplacement, path, flags);
	replacement = expanded;
	fileCharset = "";
	if(legacyCharset::changes(expanded) || legacyCharset::changes(givenSearch())) fileCharset = legacyCharset::ofFile(path);
	if(!fileCharset.empty() && legacyCharset::changes(expanded)) {
		replacement = encoding::converted(expanded, fileCharset, "UTF-8").value_or(expanded);
	}
	useSearchFor(path);
}

void textReplacer::requireEncodable(const std::string& path) const {
	if(!fileCharset.empty() && legacyCharset::changes(expanded)) legacyCharset::fromUtf8(expanded, fileCharset, path);
}

std::vector<textReplacer::found> textReplacer::allIn(std::string_view text) const {
	std::vector<found> matches;
	eachFrom(text, 0, [&matches](found match) {
		matches.push_back(std::move(match));
		return true;
	});
	return matches;
}

std::optional<textReplacer::found> textReplacer::firstIn(std::string_view text) const {
	std::optional<found> first;
	eachFrom(text, 0, [&first](found match) {
		first = std::move(match);
		return false;
	});
	return first;
}

literalReplacer::literalReplacer(const std::string& search, const std::string& replacement)
	: textReplacer(replacement), given(text::replace("\r\n", "\n", search)), search(given) {
	if(search.empty()) fail("search text is empty");
}

// A text with a character the charset lacks is in no such file, and is looked for as it was given.
void literalReplacer::useSearchFor(const std::string&) {
	search = given;
	if(charset().empty() || !legacyCharset::changes(given)) return;
	const std::string bytes = encoding::converted(given, charset(), "UTF-8").value_or(given);
	if(legacyCharset::toUtf8(bytes, charset()) == given) search = bytes;
}

std::size_t literalReplacer::windowLines() const {
	return static_cast<std::size_t>(text::countOf(search, "\n")) + 1;
}

void literalReplacer::eachFrom(std::string_view text, std::size_t from, const std::function<bool(found)>& visit) const {
	std::size_t position = text.find(search, from);
	while(position != text::npos && visit(found{position, search.size(), replacementText()})) {
		position = text.find(search, position + search.size());
	}
}

regexReplacer::regexReplacer(const std::string& barePattern, const std::string& modifiers,
	const std::string& replacement, std::size_t windowLines)
	: textReplacer(replacement), given(barePattern), modifiers(modifiers), window(windowLines),
		seeksMark(leadingMark::isNamedInPattern(barePattern)) {
	usePattern(barePattern);
	regexTools::requireReferencedGroups(barePattern, modifiers, replacement);
}

bool regexReplacer::seeksCarriageReturn() const {
	return regex::matches(CARRIAGE_RETURN, given);
}

bool regexReplacer::seesTextStart() const {
	return regex::matches(SEES_TEXT_START, given);
}

// In a single-byte charset PCRE knows no upper and lower case outside ASCII.
void regexReplacer::useSearchFor(const std::string& path) {
	if(charset().empty() || !legacyCharset::changes(given)) {
		usePattern(given);
		return;
	}
	if(text::contains(modifiers, "i")) {
		fail(shownPath::of(path) + " is " + charset() + ", where ft cannot ignore the case of a letter outside ASCII; "
			"name both cases in the pattern, as [\u00c9\u00e9], without ignore_case (-i)");
	}
	usePattern(legacyCharset::fromUtf8(given, charset(), path));
}

void regexReplacer::usePattern(const std::string& barePattern) {
	pattern = regexTools::delimit(barePattern, modifiers);
}

void regexReplacer::eachFrom(std::string_view text, std::size_t from, const std::function<bool(found)>& visit) const {
	std::size_t mark = 0;
	if(!seeksMark) mark = leadingMark::lengthIn(text);
	if(mark == 0) {
		regex::eachSubstitution(pattern, replacementText(), text, visit, from);
	} else {
		const auto visitBehindMark = [mark, &visit](found match) {
			match.offset += mark;
			return visit(std::move(match));
		};
		regex::eachSubstitution(pattern, replacementText(), text.substr(mark), visitBehindMark,
			std::max(from, mark) - mark);
	}
	if(regex::lastFailed()) fail("regex engine failed on pattern " + pattern);
}
