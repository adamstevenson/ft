#include "codeReader.h"

#include <algorithm>
#include <utility>

namespace {
	// The words of JavaScript a value may follow, but for those only a text does.
	const std::string BEFORE_VALUE = "return|typeof|case|in|of|instanceof|do|else|new|void|delete|throw|yield|await";
	// What stands before a /pattern/; after anything else a / divides. A } is left out, for the /> of b={c} />.
	const std::string BEFORE_PATTERN = "~(?:[(,=:\\[!&|?{;]|=>|(?<!\\+)\\+|(?<!-)-|(?<![\\w$.])(?:" + BEFORE_VALUE
		+ "))$~";
	const std::string BEFORE_TEXT = "~(?<![\\w$.])(?:" + BEFORE_VALUE
		+ "|from|import|default|as|is|extends|keyof|readonly|static|async|get|set)$~";
	// The same for Perl, where a word may also name a variable.
	const std::string BEFORE_PERL_PATTERN = "~(?:[(,=:!&|?{;\\x7E]|(?<![\\w$@%&>-])"
		"(?:split|grep|map|if|unless|while|until|and|or|not|return|when))$~";
	const std::string ESCAPE_WORD = "~\\bescape\\s*$~i";
	// Enough to hold the longest of these words and the character before it.
	constexpr std::size_t LOOKED_BACK = 12;
	// What stands before the : of an address in a page, in the text between tags or in a style.
	const std::string SCHEME = "~(?:(?<![\\w$])[A-Za-z][\\w+.-]*|[}>])$~";
	const std::string CASE_LABEL = "~(?:^|[;{}])\\s*(?:case\\s+[\\w$.]+|default)$~";
	// None stands so deep. Past that many all readings of a text are alike again, and one goes on for all.
	constexpr std::size_t MOST_PARENTHESES = 15;
	// How far the end of a text is looked for in Perl's documentation, so that a line full of openings is not searched
	// to its end for each.
	constexpr std::size_t LONGEST_IN_POD = 2000;
	// Enough for a scheme or a label.
	constexpr std::size_t LABEL_LOOK = 80;

	// The end of what stands before a place.
	std::string_view lookedBack(std::string_view line, std::size_t at, std::size_t length) {
		const std::size_t start = at - std::min(at, length);
		return line.substr(start, at - start);
	}
}

bool codeReader::isAlike(const codeReader& other) const {
	const bool isTextAlike = quote == '\0'
		|| (isTriple == other.isTriple && isVerbatim == other.isVerbatim && hasEscapes == other.hasEscapes);
	return quote == other.quote && isTextAlike && isInComment == other.isInComment && isInPod == other.isInPod
		&& isInPage == other.isInPage && last == other.last && mayStartWithPattern == other.mayStartWithPattern
		&& insertions == other.insertions
		&& heredocs == other.heredocs && rawTextEnd == other.rawTextEnd && perlText == other.perlText
		&& numberParentheses == other.numberParentheses
		&& substitutionParentheses == other.substitutionParentheses;
}

bool codeReader::startsPod(std::string_view line) {
	return line.size() > 1 && line[0] == '=' && text::isWordByte(line[1]) && !endsPod(line);
}

void codeReader::followPod(std::string_view line) {
	if(endsPod(line)) {
		isInPod = false;
	} else if(!isAwayFromCode() && startsPod(line)) {
		isInPod = true;
	}
}

bool codeReader::startsComment(std::string_view line, std::size_t at) const {
	for(const std::string& mark : lexis.lineComments) {
		// In a page # is the start of a style's selector.
		if(isInPage && mark == "#") continue;
		if(line.substr(at, mark.size()) != mark) continue;
		char before = ' ';
		if(at > 0) before = line[at - 1];
		// In Perl only the # of $#list is code.
		if(lexis.isPerl) return before != '$';
		// $#, ${name#prefix} and PHP's #[attribute] are code.
		if(mark == "#") return (before == ' ' || before == '\t' || before == ';') && line.substr(at + 1, 1) != "[";
		return mark != "//" || !isInAddress(line, at);
	}
	return false;
}

bool codeReader::isInAddress(std::string_view line, std::size_t at) const {
	if(at == 0 || line[at - 1] != ':') return false;
	if(!lexis.isJavascript && !(lexis.hasPlainUrls && isOutsidePhp())) return false;
	const std::string_view next = line.substr(at + 2, 1);
	if(next.empty() || next == " " || next == "\t") return false;
	const std::string_view before = lookedBack(line, at - 1, LABEL_LOOK);
	return regex::matches(SCHEME, before) && !regex::matches(CASE_LABEL, before);
}

bool codeReader::isInPathPattern(std::string_view line, std::size_t at) {
	if(!lexis.isJavascript || at == 0 || (line[at - 1] != '/' && !text::isWordByte(line[at - 1]))) return false;
	if(!hasNoCommentEnd) hasNoCommentEnd = line.find("*/", at + 2) == text::npos;
	return hasNoCommentEnd;
}

bool codeReader::opensText(std::string_view line, std::size_t at) const {
	// Perl's $', $" and $` are variables.
	if(lexis.isPerl && at > 0 && line[at - 1] == '$') return false;
	return !isLifetime(line, at) && !isInTagText(line, at);
}

// The ' of <p>Don't</p> or {name}'s in JavaScript, where no text of the code starts right after a word but a keyword.
bool codeReader::isInTagText(std::string_view line, std::size_t at) const {
	if(!lexis.isJavascript || at == 0 || line[at] == '`') return false;
	const char before = line[at - 1];
	const std::string_view next = line.substr(at, 3);
	const bool isPossessive = next.starts_with("'s")
		&& (next.size() == 2 || (!text::isWordByte(next[2]) && next[2] != '\''));
	if(isPossessive && (before == '}' || text::isWordByte(before))) return true;
	if(!text::isWordByte(before)) return false;
	return !regex::matches(BEFORE_TEXT, lookedBack(line, at, LOOKED_BACK));
}

void codeReader::followUrl(std::string_view line, std::size_t at) {
	if(line[at] == ')' && urlParentheses > 0) urlParentheses--;
	if(line[at] != '(') return;
	if(urlParentheses > 0 || (isOutsidePhp() && line.substr(0, at).ends_with("url"))) urlParentheses++;
}

void codeReader::followArithmetic(std::string_view line, std::size_t at) {
	if(line[at] == ')' && numberParentheses > 0) numberParentheses--;
	if(line[at] != '(') return;
	const std::string_view before = line.substr(0, at);
	if(numberParentheses > 0) {
		numberParentheses++;
	} else if(before.ends_with('(') && !before.ends_with("\\(")) {
		numberParentheses = 2;
	}
}

void codeReader::followSubstitution(char character) {
	if(character == ')' && substitutionParentheses > 0) substitutionParentheses--;
	if(character != '(' || substitutionParentheses == MOST_PARENTHESES) return;
	if(substitutionParentheses > 0 || last == '$') substitutionParentheses++;
}

// 1'000'000 is one number: its ' opens no text.
std::size_t codeReader::lastOfNumber(std::string_view line, std::size_t at) {
	if(!text::isDigits(line.substr(at, 1)) || (at > 0 && text::isWordByte(line[at - 1]))) return at;
	const std::size_t length = line.size();
	std::size_t end = at + 1;
	while(end < length && (text::isWordByte(line[end])
		|| (line[end] == '\'' && end + 1 < length && text::isWordByte(line[end + 1])))) {
		end++;
	}
	return end - 1;
}

// 'a in <'a> or &'a str, where 'x' and '\n' are texts.
bool codeReader::isLifetime(std::string_view line, std::size_t at) const {
	if(!lexis.hasLifetimes || line[at] != '\'') return false;
	const std::string_view next = line.substr(at + 1, 2);
	return !next.starts_with('\\') && (next.size() < 2 || next[1] != '\'');
}

std::size_t codeReader::codeStart(std::string_view line) {
	if(heredocs.empty()) return 0;
	const heredocEnding& heredoc = heredocs.front();
	const std::size_t word = text::leadingRun(line, heredoc.indent);
	const std::size_t end = word + heredoc.word.size();
	if(!line.substr(word).starts_with(heredoc.word) || !endsHeredocBefore(line.substr(end))) return line.size();
	heredocs.pop_front();
	return end;
}

// In PHP the statement goes on after the word, and in a shell the $( around the here-document may end there.
bool codeReader::endsHeredocBefore(std::string_view rest) const {
	if(rest.empty()) return true;
	if(lexis.isInPages) return !text::isWordByte(rest.front());
	return (substitutionParentheses > 0 || (lexis.isShell && !insertions.empty())) && rest.starts_with(')');
}

void codeReader::openHeredoc(std::string_view line, std::size_t at) {
	if(lexis.heredoc.empty() || isInPage || isInPod || numberParentheses > 0 || line.substr(at, 2) != "<<") return;
	const std::optional<regex::match> opened = regex::first(lexis.heredoc, line, at);
	if(!opened) return;
	const std::string& marks = lexis.indentedHeredocs;
	std::string_view indent;
	if(marks.empty() || text::contains(marks, line.substr(at + 2, 1))) indent = " \t";
	if(lexis.isShell && !indent.empty()) indent = "\t";
	heredocs.push_back({(*opened)[1], indent});
}

bool codeReader::crossesToOrFromPage(std::string_view line, std::size_t at) {
	const std::string_view mark = line.substr(at, 2);
	if(isInPage) {
		if(mark != "<?" || line.substr(at).starts_with("<?xml")) return false;
	} else if(mark != "?>" || quote != '\0' || isInComment) {
		return false;
	}
	isInPage = !isInPage;
	std::swap(quote, quoteAcross);
	return true;
}

std::size_t codeReader::openText(std::string_view line, std::size_t at) {
	quote = line[at];
	char before = ' ';
	if(at > 0) before = line[at - 1];
	isVerbatim = lexis.hasVerbatimTexts && (before == '@' || line.substr(0, at).ends_with("@$"));
	isTriple = lexis.hasTripleQuotes && !isVerbatim && line.substr(at, 3) == std::string(3, quote);
	// The shell's $'...' has escapes though its '...' has none.
	const bool isRaw = before != '$' && lexis.rawQuotes.find(quote) != std::string::npos;
	hasEscapes = !isRaw && !isVerbatim && !(isTriple && lexis.hasRawTriples) && !isEscapeClause(line, at);
	// In the words of Perl's documentation a quote may stand alone, and the ' of main'name parts names.
	endsWithLine = lexis.isPerl && (isInPod || (quote == '\'' && text::isWordByte(before)));
	if(isTriple) return at + 2;
	return at;
}

bool codeReader::isEscapeClause(std::string_view line, std::size_t at) const {
	if(!lexis.hasEscapeClauses || line.substr(at, 3) != "'\\'" || line.substr(at + 3, 1) == "'") return false;
	return regex::matches(ESCAPE_WORD, lookedBack(line, at, LOOKED_BACK));
}

bool codeReader::opensInsertion(std::string_view line, std::size_t at) const {
	if(line[at] != '$') return false;
	if(lexis.isJavascript) return quote == '`' && line.substr(at + 1, 1) == "{";
	return lexis.isShell && quote == '"' && line.substr(at + 1, 1) == "(";
}

std::size_t codeReader::readInText(std::string_view line, std::size_t at) {
	if(line[at] == '\\' && hasEscapes) return at + 1;
	if(opensInsertion(line, at)) {
		char closing = '}';
		if(line[at + 1] == '(') closing = ')';
		insertions.push_back({quote, line[at + 1], closing});
		quote = '\0';
		return at + 1;
	}
	if(line[at] != quote) return at;
	if(isVerbatim && line.substr(at + 1, 1) == "\"") return at + 1;
	if(!isTriple) {
		quote = '\0';
	} else if(line.substr(at, 3) == std::string(3, quote)) {
		quote = '\0';
		return at + 2;
	}
	return at;
}

std::size_t codeReader::openRawText(std::string_view line, std::size_t at) {
	const rawText::opening opened = lexis.rawTextAt(line, at);
	if(opened.length == 0) return at;
	rawTextEnd = opened.end;
	return at + opened.length - 1;
}

std::size_t codeReader::readInRawText(std::string_view line, std::size_t at) {
	const std::size_t end = line.find(rawTextEnd, at);
	if(end == text::npos) return line.size();
	at = end + rawTextEnd.size() - 1;
	rawTextEnd.clear();
	return at;
}

// In the documentation a word such as s may stand before a bracket, and one that does not close soon opens no text.
std::size_t codeReader::readPerlText(std::string_view line, std::size_t at, const perlTexts::opened& opened) {
	if(!opened.text.isOpen()) return at;
	perlText = opened.text;
	if(!isInPod) return perlTexts::readOn(line, opened.start, perlText);
	const std::size_t last = perlTexts::readOn(line.substr(0, opened.start + LONGEST_IN_POD), opened.start, perlText);
	if(!perlText.isOpen()) return last;
	perlText = {};
	return at;
}

// ?> ends PHP in a comment too, and <? starts it in one of the page's.
std::size_t codeReader::lastOfComment(std::string_view line, std::size_t at) const {
	if(!lexis.isInPages) return line.size();
	std::string_view mark = "?>";
	if(isInPage) mark = "<?";
	return std::min(line.find(mark, at), line.size()) - 1;
}

std::size_t codeReader::endOfPattern(std::string_view line, std::size_t at) {
	if(!lexis.isJavascript && !lexis.isPerl) return at;
	if(!mayPrecedePattern(line.substr(0, at))) return at;
	if(lexis.isPerl) return readPerlText(line, at, perlTexts::patternAt(at));
	bool isInClass = false;
	std::size_t classStart = at;
	for(std::size_t end = at + 1; end < line.size(); end++) {
		const char character = line[end];
		if(character == '\\') end++;
		if(character == '[' && !isInClass) {
			if(end >= unclosedFrom) return at;
			isInClass = true;
			classStart = end;
		}
		if(character == ']') isInClass = false;
		if(character == '/' && !isInClass) return end;
	}
	if(isInClass) unclosedFrom = classStart;
	return at;
}

bool codeReader::mayPrecedePattern(std::string_view before) const {
	const std::string* pattern = &BEFORE_PATTERN;
	if(lexis.isPerl) pattern = &BEFORE_PERL_PATTERN;
	before = before.substr(0, before.find_last_not_of(" \t") + 1);
	if(before.empty() && lexis.isPerl) return mayStartWithPattern;
	if(before.empty()) return last == '\0' || regex::matches(*pattern, std::string_view(&last, 1));
	if(text::contains(")]}0123456789", before.substr(before.size() - 1))) return false;
	return regex::matches(*pattern, lookedBack(before, before.size(), LOOKED_BACK));
}

char codeReader::enclosed(char character) {
	if(insertions.empty()) return character;
	insertion& innermost = insertions.back();
	if(character == innermost.opening) innermost.open++;
	if(character != innermost.closing) return character;
	if(innermost.open > 0) {
		innermost.open--;
		return character;
	}
	quote = innermost.quote;
	insertions.pop_back();
	isTriple = false;
	isVerbatim = false;
	hasEscapes = true;
	return quote;
}

void codeReader::endLine() {
	const bool isLong = !endsWithLine && lexis.longQuotes.find(quote) != std::string::npos;
	const bool runsOn = isTriple || isVerbatim || isLong;
	if(isInPage || !runsOn) quote = '\0';
	quoteAcross = '\0';
	urlParentheses = 0;
	unclosedFrom = text::npos;
	hasNoCommentEnd = false;
}
