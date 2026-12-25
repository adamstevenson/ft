#include "bracePairs.h"

#include "regex.h"

#include <utility>

namespace {
	// A line that starts with one of these goes on with the statement before it.
	constexpr std::string_view CONTINUING = "?:.,)=&|+";
	// A } before one of these ends a value, and the header it stands in goes on.
	constexpr std::string_view AFTER_VALUE = "?:.,)=&|+>{";
	// case 1: or public:, after which a statement of its own begins.
	const std::string LABEL = "~^[\\s}]*(?:case\\b.*|\\w[\\w ]*):~";
	// A tag of a page or of JSX, which only holds the blocks in it.
	const std::string TAG = "~(?:^|\\breturn|[=(&?:>])\\s*<[A-Za-z>]~";
	// Where on a line one is looked for: a line of a megabyte may have thousands below it.
	constexpr std::size_t TAG_LOOK = 500;
	// A line that starts no statement which goes on below it: <?php, #ifdef X, and a macro alone as BEGIN_NAMESPACE.
	const std::string MARK = "~^\\s*+(?:<\\?(?:php)?\\s*+$|[A-Z_][A-Z0-9_]*+\\s*+$|#\\s*+(?:if|ifdef|ifndef|else|elif"
		"|endif|define|undef|include|pragma|error|region|endregion)\\b)~";
	const std::string SHELL_FUNCTION = "~^\\s*function\\s~";
}

void bracePairs::meet(conditionalCode::directive directive) {
	using conditionalCode::directive::NONE;
	using conditionalCode::directive::IF;
	using conditionalCode::directive::ELSE;
	using conditionalCode::directive::ENDIF;
	if(!conditions.empty()) {
		auto& [hasCode, firstEnd] = conditions.back();
		if(directive == NONE || directive == IF) hasCode = true;
		if(directive == ELSE && hasCode) {
			if(!firstEnd) firstEnd = std::move(now);
			now = position();
		}
		if(directive == ENDIF) {
			if(firstEnd) now = std::move(*firstEnd);
			conditions.pop_back();
		}
	}
	if(directive == IF) conditions.emplace_back();
}

void bracePairs::startLine(std::size_t index, bool isInText) {
	line = index;
	isAtLineStart = !isInText;
	valuesOnLine.clear();
}

void bracePairs::take(char character) {
	if(isAtLineStart) {
		leaveUnclosed();
		if(startsStatement(character)) now.open.back().statement = text::npos;
		isAtLineStart = false;
	}
	if(lexis.hasInitializers) now.initializers.take(character);
	findValue(character);
	enclosure& innermost = now.open.back();
	if(character == '}') {
		closeBrace();
	} else if(character == ')' || character == ']') {
		if(innermost.opening != '{') closeParentheses();
	} else if(character == ';' || (character == ',' && isList(innermost))) {
		innermost.statement = text::npos;
	} else if(character != ',' || innermost.statement != text::npos) {
		if(innermost.statement == text::npos) {
			innermost.statement = line;
			innermost.parameters = text::npos;
		}
		openBracket(character);
	}
	now.last = character;
	now.lastLine = line;
}

// A lone ( in the words of a page or between tags: what a ( encloses is not written further out than its line.
void bracePairs::leaveUnclosed() {
	const std::size_t indent = lineShape::indentOf(lines[line]);
	std::vector<enclosure>& open = now.open;
	while(open.back().opening != '{' && indent < lineShape::indentOf(lines[open.back().header])) open.pop_back();
}

bool bracePairs::startsStatement(char character) const {
	const enclosure& around = now.open.back();
	if(around.statement == text::npos) return false;
	if(isInTag(lines[around.statement])) return true;
	if(now.last != '\\' && regex::matches(MARK, lines[around.statement])) return true;
	if(isAfterAttribute(character)) return true;
	if(isList(around) || now.initializers.isInList()) return false;
	if(isAfterLabel()) return true;
	if(character == '{') return lexis.isShell && !isShellFunction();
	if(lineShape::indentOf(lines[line]) > lineShape::indentOf(lines[around.statement])) return false;
	if(now.last == '=' || now.last == '\\' || (now.last == ',' && isStyleSheet)) return false;
	return CONTINUING.find(character) == text::npos && !lineShape::startsWithWord(lines[line], "where");
}

bool bracePairs::isAfterLabel() const {
	return now.last == ':' && regex::matches(LABEL, lines[now.lastLine]);
}

// In parentheses the attributes of a JSX tag follow one another with nothing between them.
bool bracePairs::isAfterAttribute(char character) const {
	return lexis.isJavascript && now.last == '}' && isList(now.open.back())
		&& CONTINUING.find(character) == text::npos;
}

bool bracePairs::isInTag(std::string_view statement) const {
	if(!lexis.isJavascript && !lexis.isInPages) return false;
	statement = statement.substr(0, TAG_LOOK);
	return text::contains(statement, "<") && regex::matches(TAG, statement);
}

// Another command does not take the { below it for a body.
bool bracePairs::isShellFunction() const {
	return now.last == ')' || regex::matches(SHELL_FUNCTION, lines[now.open.back().statement]);
}

void bracePairs::findValue(char character) {
	if(now.last != '}' || now.lastLine != line || AFTER_VALUE.find(character) == text::npos || pairs.empty()) return;
	if(pairs.back().first == line && pairs.back().last == line) valuesOnLine.push_back(pairs.size() - 1);
}

void bracePairs::openBracket(char character) {
	if(character != '{' && character != '(' && character != '[') return;
	std::size_t header = now.open.back().statement;
	// Of a chain of calls each has a block of its own.
	if(character == '(' || character == '[' || lineShape::firstOf(lines[line]) == '.') header = line;
	// The value of an attribute, which may stand below others that have none.
	if(lexis.isJavascript && now.last == '=' && isList(now.open.back())) header = line;
	enclosure opened = {character, header, text::npos, pairs.size()};
	if(character == '{') {
		now.openBraces++;
		opened.inHeader = takeFromHeader(header);
	}
	now.open.push_back(std::move(opened));
}

// What the header of a { that opens now holds: the pairs in its parentheses that start on its first line, and the
// values before it on that line. Each is taken once, which keeps the time linear.
std::vector<std::size_t> bracePairs::takeFromHeader(std::size_t header) {
	std::vector<std::size_t> taken;
	if(header == line) taken.swap(valuesOnLine);
	const std::size_t first = std::exchange(now.open.back().parameters, text::npos);
	const auto known = pairsFrom.find(header);
	if(first == text::npos || known == pairsFrom.end()) return taken;
	std::vector<std::size_t>& places = known->second;
	while(!places.empty() && places.back() >= first) {
		taken.push_back(places.back());
		places.pop_back();
	}
	return taken;
}

void bracePairs::closeParentheses() {
	const std::size_t first = now.open.back().closedBefore;
	now.open.pop_back();
	std::size_t& parameters = now.open.back().parameters;
	if(parameters == text::npos) parameters = first;
}

void bracePairs::closeBrace() {
	std::vector<enclosure>& open = now.open;
	if(now.openBraces == 0) return;
	while(open.back().opening != '{') open.pop_back();
	addPair(open.back());
	open.pop_back();
	now.openBraces--;
	// In the parentheses of a function its parameters may be taken apart between braces.
	if(!isList(open.back()) && !now.initializers.isInList()) open.back().statement = text::npos;
}

void bracePairs::addPair(const enclosure& added) {
	for(const std::size_t place : added.inHeader) isInHeader[place] = true;
	pairsFrom[added.header].push_back(pairs.size());
	pairs.push_back({added.header, line});
	isInHeader.push_back(false);
}

std::vector<lineSpan> bracePairs::found() && {
	std::size_t index = 0;
	std::erase_if(pairs, [&](const lineSpan&) { return isInHeader[index++]; });
	return std::move(pairs);
}
