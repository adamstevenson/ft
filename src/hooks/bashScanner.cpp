#include "bashScanner.h"

#include <algorithm>
#include <array>

namespace {
	bool isBlank(char letter) {
		return letter == ' ' || letter == '\t';
	}

	bool isOneOf(char letter, std::string_view letters) {
		return letters.find(letter) != std::string_view::npos;
	}

	bool endsWord(char letter) {
		return isOneOf(letter, " \t\n;&|<>()");
	}

	bool isName(std::string_view word) {
		return !word.empty() && std::ranges::all_of(word, [](char letter) {
			return letter == '_' || (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'z')
				|| (letter >= 'A' && letter <= 'Z');
		});
	}

	bool isNumber(std::string_view word) {
		return !word.empty() && std::ranges::all_of(word, [](char letter) { return letter >= '0' && letter <= '9'; });
	}

	// Whether a line of an unquoted here-doc goes on in the next one.
	bool isJoinedToNext(std::string_view line) {
		const std::size_t last = line.find_last_not_of('\\');
		std::size_t backslashes = line.size();
		if(last != std::string_view::npos) backslashes = line.size() - last - 1;
		return backslashes % 2 == 1;
	}
}

bool bashScanner::isReserved(std::string_view word) {
	static constexpr std::array<std::string_view, 11> WORDS = {"do", "then", "else", "if", "elif", "while", "until",
		"!", "{", "time", "coproc"};
	return std::ranges::find(WORDS, word) != WORDS.end();
}

void bashScanner::readCommands(textSpan region) {
	const partCounts before = counts();
	read(region, frame());
	if(isLost || frames.size() > 1) {
		giveUpFrom(startOfUnread(), before);
	} else {
		endCall();
		if(pendingCount > 0) parts.isWhole = false;
	}
}

void bashScanner::readRunsOf(std::size_t hereDocIndex) {
	const partCounts before = counts();
	frame base;
	base.kind = place::hereDocText;
	base.isInHereDoc = true;
	base.current = {.kind = holder::hereDoc, .index = hereDocIndex};
	read(parts.hereDocs[hereDocIndex].text, base);
	if(!isLost && frames.size() == 1) return;
	parts.hereDocs[hereDocIndex].isReadable = false;
	giveUpFrom(startOfUnread(), before);
}

bashScanner::partCounts bashScanner::counts() const {
	return {.calls = parts.calls.size(), .hereDocs = parts.hereDocs.size(), .comments = parts.comments.size()};
}

// Where the command starts in which it stopped.
std::size_t bashScanner::startOfUnread() const {
	const frame& base = frames.front();
	if(base.call) return parts.calls[*base.call].range.start;
	if(frames.size() > 1) return frames[1].start;
	return at;
}

// What was found from there on may be something else to bash.
void bashScanner::giveUpFrom(std::size_t start, const partCounts& before) {
	parts.isWhole = false;
	const std::size_t calls = parts.calls.size();
	for(std::size_t index = before.calls; index < calls; index++) {
		if(parts.calls[index].range.start >= start) parts.calls[index].isWhole = false;
	}
	const std::size_t hereDocs = parts.hereDocs.size();
	for(std::size_t index = before.hereDocs; index < hereDocs; index++) {
		if(parts.hereDocs[index].opener.start >= start) parts.hereDocs[index].isEnded = false;
	}
	const auto first = parts.comments.begin() + static_cast<std::ptrdiff_t>(before.comments);
	parts.comments.erase(std::remove_if(first, parts.comments.end(),
		[&](const textSpan& comment) { return comment.start >= start; }), parts.comments.end());
}

void bashScanner::read(textSpan region, const frame& base) {
	at = region.start;
	limit = region.end;
	regionEnd = region.end;
	isInBackticks = false;
	isLost = false;
	frames = {base};
	pending = {{}};
	pendingCount = 0;
	while(!isLost && at < regionEnd) step();
}

void bashScanner::step() {
	if(at == limit) {
		closeBackticks();
		return;
	}
	switch(frames.back().kind) {
		case place::commands:
		case place::group: stepInCommands(); break;
		case place::array: stepInArray(); break;
		case place::pattern: stepInPattern(); break;
		case place::condition: stepInCondition(); break;
		case place::subscript: stepInSubscript(); break;
		case place::quotes: stepInQuotes(); break;
		case place::braces: stepInBraces(); break;
		case place::arithmetic: stepInArithmetic(); break;
		case place::hereDocText: readExpansion(); break;
	}
}

void bashScanner::stepInCommands() {
	switch(text[at]) {
		case ' ':
		case '\t':
			endWord();
			pass(1);
			break;
		case '\n': endLine(); break;
		case ';': endClause(); break;
		case '&': readAmpersand(); break;
		case '|': readBar(); break;
		case '<':
		case '>': readAngle(); break;
		case '(': openBracket(); break;
		case ')': closeBracket(); break;
		case '[': readSquareBracket(); break;
		case '#':
			if(frames.back().wordStart) {
				pass(1);
			} else {
				passComment();
			}
			break;
		default: readWordPart();
	}
}

// The words of a=(...).
void bashScanner::stepInArray() {
	const char letter = text[at];
	const bool isInWord = frames.back().wordStart.has_value();
	if(letter == '\n' && pendingCount > 0) {
		isLost = true;
	} else if(isBlank(letter) || letter == '\n') {
		frames.back().wordStart.reset();
		pass(1);
	} else if(letter == '#' && !isInWord) {
		passComment();
	} else if(letter == '[' && !isInWord) {
		beginWord();
		push(place::subscript);
		pass(1);
	} else if(isOneOf(letter, "<>") && following() == '(') {
		beginWord();
		openRun(2);
	} else if(letter == '(' && isInWord) {
		push(place::pattern);
		pass(1);
	} else if(letter == ')') {
		frames.pop_back();
		pass(1);
	} else if(endsWord(letter)) {
		isLost = true;
	} else {
		readWordPart();
	}
}

// Of @(...) and the like, and of a (...) behind =~. Nothing but quotes and expansions means anything there.
void bashScanner::stepInPattern() {
	const char letter = text[at];
	if(letter == '(') {
		push(place::pattern);
		pass(1);
	} else if(letter == ')') {
		frames.pop_back();
		pass(1);
	} else if(isOneOf(letter, "<>") && following() == '(') {
		isLost = true;
	} else {
		readWordPart();
	}
}

// Of [[ ... ]]. A # there starts a comment only where a word may start, and hides the ]] behind it.
void bashScanner::stepInCondition() {
	const char letter = text[at];
	const bool isInWord = frames.back().wordStart.has_value();
	const bool isInExpression = frames.back().isAtExpression;
	if(isAtEndOfCondition()) {
		pass(2);
		frames.pop_back();
	} else if(isOneOf(letter, "<>") && following() == '(') {
		beginWord();
		openRun(2);
	} else if(letter == '(' && (isInWord || isInExpression)) {
		isLost = wordSoFar() == "!";
		beginWord();
		push(place::pattern);
		pass(1);
	} else if(letter == '|' && isInExpression) {
		beginWord();
		pass(1);
	} else if(isOneOf(letter, "&|") && following() == letter) {
		endWordOfCondition();
		pass(2);
	} else if(letter == '\n' && pendingCount > 0) {
		isLost = true;
	} else if(isBlank(letter) || isOneOf(letter, "\n()<>")) {
		endWordOfCondition();
		pass(1);
	} else if(isOneOf(letter, ";&|") || (letter == '#' && !isInWord && !isInExpression)) {
		isLost = true;
	} else {
		readWordPart();
	}
}

// Of name[...]= and of the [...]= in an array. Bash takes the blanks and operators in one for plain letters, but not
// those behind a [ that begins no such thing.
void bashScanner::stepInSubscript() {
	const char letter = text[at];
	if(letter == ']') {
		frames.pop_back();
		pass(1);
	} else if(letter == '[') {
		push(place::subscript);
		pass(1);
	} else if(endsWord(letter)) {
		isLost = true;
	} else if(letter == '\'') {
		passQuotesInExpansion();
	} else {
		readWordPart();
	}
}

void bashScanner::stepInQuotes() {
	if(text[at] != '"') {
		readExpansion();
		return;
	}
	frames.pop_back();
	pass(1);
}

// Bash looks for the } past quoted texts, also when the ${...} stands in quotes itself.
void bashScanner::stepInBraces() {
	noteLetterInBraces();
	const char letter = text[at];
	const frame& here = frames.back();
	const bool isEscapedQuote = letter == '$' && following() == '\'';
	const bool isRunInWord = isOneOf(letter, "<>") && following() == '(' && !here.isInQuotes;
	if(letter == '}') {
		frames.pop_back();
		pass(1);
	} else if(isRunInWord || (here.isInHereDoc && (isOneOf(letter, "'\"") || isEscapedQuote))) {
		isLost = true;
	} else if(letter == '"') {
		push(place::quotes);
		pass(1);
	} else if(letter == '\'') {
		passQuotesInExpansion();
	} else if(isEscapedQuote && (!here.isInQuotes || here.part == braced::pattern)) {
		passEscapedQuotes();
	} else {
		readExpansion();
	}
}

// Between double quotes, $'...' is a text of its own only in a pattern, as in ${name%$'\''}.
void bashScanner::noteLetterInBraces() {
	constexpr std::string_view SIGNS = "#%^,~:-=?+/";
	const char letter = text[at];
	frame& here = frames.back();
	if(here.part == braced::name && isOneOf(letter, "%#/^,") && at > here.start + 2) {
		here.part = braced::pattern;
	} else if(here.part == braced::name && isOneOf(letter, SIGNS)) {
		here.part = braced::sign;
	} else if(here.part == braced::sign && !isOneOf(letter, SIGNS)) {
		here.part = braced::word;
	}
}

// Of $((...)) and ((...)). A bracket that closes alone shows that it was a ( in a $(...) or in another (.
void bashScanner::stepInArithmetic() {
	frame& here = frames.back();
	const char letter = text[at];
	if(letter == '(') {
		here.openBrackets++;
		pass(1);
	} else if(letter == ')' && here.openBrackets > 0) {
		here.openBrackets--;
		pass(1);
	} else if(letter == ')' && following() == ')') {
		frames.pop_back();
		pass(2);
	} else if(letter == ')' || (letter == '$' && following() == '\'')) {
		isLost = true;
	} else if(letter == '"') {
		push(place::quotes);
		pass(1);
	} else if(letter == '\'') {
		passQuotesInExpansion();
	} else {
		readExpansion();
	}
}

// The letter that far behind this one, 0 at the end.
char bashScanner::following(std::size_t distance) const {
	if(at + distance >= limit) return 0;
	return text[at + distance];
}

void bashScanner::pass(std::size_t count) {
	at = std::min(at + count, limit);
}

void bashScanner::passSingleQuotes() {
	const std::size_t closing = text.find('\'', at + 1);
	if(closing >= limit) {
		isLost = true;
		return;
	}
	at = closing + 1;
}

// In a place where bash may run a $(...) all the same, though it looks for the end past the quotes.
void bashScanner::passQuotesInExpansion() {
	const std::size_t start = at;
	passSingleQuotes();
	const std::string_view passed = text.substr(start, at - start);
	const bool holdsRun = passed.find("$(") != std::string_view::npos || passed.find('`') != std::string_view::npos;
	if(holdsRun) isLost = true;
}

// From the $ of $'...'.
void bashScanner::passEscapedQuotes() {
	pass(2);
	while(at < limit && text[at] != '\'') {
		if(text[at] == '\\') pass(1);
		pass(1);
	}
	if(at == limit) isLost = true;
	pass(1);
}

void bashScanner::passComment() {
	const std::size_t end = std::min(text.find('\n', at), limit);
	parts.comments.push_back({.start = at, .end = end});
	at = end;
}

void bashScanner::readWordPart() {
	if(text[at] == '\\' && following() == '\n') {
		pass(2);
		return;
	}
	beginWord();
	switch(text[at]) {
		case '\'': passSingleQuotes(); break;
		case '"':
			push(place::quotes);
			pass(1);
			break;
		case '$':
			if(following() == '\'') {
				passEscapedQuotes();
			} else {
				readDollar();
			}
			break;
		default: readExpansion();
	}
}

// A [[ where a program may stand, the [ of name[...], or a letter.
void bashScanner::readSquareBracket() {
	frame& here = frames.back();
	const bool isFirstWord = here.isAtProgram && !here.isNamingFunction && here.wordsToPattern == 0
		&& here.pattern == casePattern::none && here.target == redirection::none;
	const char behind = following(2);
	if(isFirstWord && !here.wordStart && following() == '[' && (behind == 0 || endsWord(behind))) {
		beginWord();
		pass(2);
		endWord();
		push(place::condition);
	} else if(!here.hasBracketInWord && isName(wordSoFar())) {
		here.hasBracketInWord = true;
		push(place::subscript);
		pass(1);
	} else {
		readWordPart();
		frames.back().hasBracketInWord = true;
	}
}

// A letter, or what bash expands also between double quotes.
void bashScanner::readExpansion() {
	switch(text[at]) {
		case '\\': pass(2); break;
		case '`': openBackticks(); break;
		case '$': readDollar(); break;
		default: pass(1);
	}
}

void bashScanner::readDollar() {
	const char next = following();
	if(next == '(' && following(2) == '(') {
		push(place::arithmetic);
		pass(3);
	} else if(next == '(') {
		openRun(2);
	} else if(next == '[') {
		isLost = true;
	} else if(next == '{') {
		// ${ ...; } runs commands, in new versions of bash.
		const char first = following(2);
		isLost = isBlank(first) || first == '\n' || first == '|';
		push(place::braces);
		pass(2);
	} else {
		pass(1);
	}
}

void bashScanner::push(place kind) {
	const frame& around = frames.back();
	frame opened;
	opened.kind = kind;
	opened.start = at;
	opened.isInQuotes = around.isInQuotes || around.kind == place::quotes || around.kind == place::hereDocText;
	opened.isInHereDoc = around.isInHereDoc;
	opened.current = around.current;
	opened.outer = around.outer;
	frames.push_back(opened);
}

void bashScanner::openRun(std::size_t length) {
	frame opened;
	opened.isRun = true;
	opened.start = at;
	opened.openedIn = frames.back().current;
	if(opened.openedIn.kind == holder::call) opened.outer = opened.openedIn.index;
	frames.push_back(opened);
	pending.emplace_back();
	pass(length);
}

// Behind its last character. Versions of bash differ in where they look for the text of a here-doc that has none in it.
void bashScanner::closeRun() {
	if(!pending.back().empty()) isLost = true;
	const frame closed = frames.back();
	frames.pop_back();
	pendingCount -= pending.back().size();
	pending.pop_back();
	const textSpan run = {.start = closed.start, .end = at};
	if(closed.openedIn.kind == holder::call) parts.calls[closed.openedIn.index].runs.push_back(run);
	if(closed.openedIn.kind == holder::hereDoc) parts.hereDocs[closed.openedIn.index].runs.push_back(run);
}

// Bash looks for the ` that closes it before it reads what is between them, so a quote does not hide one. It takes off
// some backslashes then, and what runs is not what stands here: such a text has no parts.
void bashScanner::openBackticks() {
	bool isChanged = false;
	std::size_t closing = at + 1;
	while(closing < limit && text[closing] != '`') {
		if(text[closing] == '\\') {
			closing++;
			if(closing < limit && isOneOf(text[closing], "`$\\\"")) isChanged = true;
		}
		closing++;
	}
	if(closing >= limit) {
		isLost = true;
		return;
	}
	openRun(1);
	if(isChanged) {
		parts.isWhole = false;
		at = closing + 1;
		closeRun();
		return;
	}
	isInBackticks = true;
	limit = closing;
}

void bashScanner::closeBackticks() {
	const frame& here = frames.back();
	if(!isInBackticks || !here.isRun || text[here.start] != '`') {
		isLost = true;
		return;
	}
	endCall();
	isInBackticks = false;
	limit = regionEnd;
	pass(1);
	closeRun();
}

void bashScanner::openBracket() {
	const frame& here = frames.back();
	if(here.wordStart) {
		openBracketInWord();
	} else if(here.pattern == casePattern::starting) {
		pass(1);
	} else if(following() == '(') {
		beginWord();
		push(place::arithmetic);
		pass(2);
	} else {
		endCall();
		push(place::group);
		frames.back().current = {};
		pass(1);
	}
}

// Of name(), a=(...) or @(...). Without the option extglob a !( is a ! and the ( of a group.
void bashScanner::openBracketInWord() {
	const std::string_view word = wordSoFar();
	if(isFunctionBracket()) {
		endCall();
		endPipeline();
		at = text.find(')', at) + 1;
	} else if(word.back() == '=') {
		push(place::array);
		pass(1);
	} else if(word != "!" && isOneOf(word.back(), "?*+@!")) {
		push(place::pattern);
		pass(1);
	} else {
		isLost = true;
	}
}

// Whether it is the bracket of name().
bool bashScanner::isFunctionBracket() const {
	std::size_t next = at + 1;
	while(next < limit && isBlank(text[next])) next++;
	return next < limit && text[next] == ')';
}

void bashScanner::closeBracket() {
	endCall();
	frame& here = frames.back();
	const bool isOpen = here.openCases == 0 && frames.size() > 1 && !(here.isRun && text[here.start] == '`');
	if(here.pattern != casePattern::none) {
		here.pattern = casePattern::none;
		endPipeline();
		pass(1);
	} else if(!isOpen) {
		isLost = true;
	} else if(here.isRun) {
		pass(1);
		closeRun();
	} else {
		frames.pop_back();
		endPipeline();
		pass(1);
	}
}

// Whether the ]] that closes a [[ stands here.
bool bashScanner::isAtEndOfCondition() const {
	if(frames.back().wordStart || text[at] != ']' || following() != ']') return false;
	const char behind = following(2);
	return behind == 0 || endsWord(behind);
}

void bashScanner::endWordOfCondition() {
	const std::string_view word = wordSoFar();
	if(word.empty()) return;
	frames.back().isAtExpression = word == "=~";
	frames.back().wordStart.reset();
}

// '' outside of a word.
std::string_view bashScanner::wordSoFar() const {
	const std::optional<std::size_t> start = frames.back().wordStart;
	if(!start) return "";
	return text.substr(*start, at - *start);
}

void bashScanner::beginCall() {
	frame& here = frames.back();
	if(here.call) return;
	const std::size_t index = parts.calls.size();
	shellCall& begun = parts.calls.emplace_back();
	begun.range = {.start = at, .end = at};
	begun.outer = here.outer;
	if(here.isAfterPipe && here.lastCall) {
		begun.previous = here.lastCall;
		parts.calls[*here.lastCall].next = index;
	}
	here.isAfterPipe = false;
	here.call = index;
	here.current = {.kind = holder::call, .index = index};
}

void bashScanner::beginWord() {
	const place kind = frames.back().kind;
	if(kind == place::commands || kind == place::group) beginCall();
	if(frames.back().wordStart) return;
	frames.back().wordStart = at;
	frames.back().hasBracketInWord = false;
}

void bashScanner::endWord() {
	frame& here = frames.back();
	if(!here.wordStart) return;
	const textSpan word = {.start = *here.wordStart, .end = at};
	here.wordStart.reset();
	if(here.target != redirection::none) {
		noteTarget(word);
		return;
	}
	parts.calls[*here.call].words.push_back(word);
	noteWord(text.substr(word.start, word.end - word.start));
}

// The number in 2>&1 is no file.
void bashScanner::noteTarget(textSpan word) {
	frame& here = frames.back();
	const std::string_view name = text.substr(word.start, word.end - word.start);
	const bool isCopied = here.target == redirection::duplicating && (name == "-" || isNumber(name));
	if(here.target != redirection::reading && !isCopied) parts.calls[*here.call].filesWritten.push_back(word);
	here.target = redirection::none;
}

void bashScanner::noteWord(std::string_view word) {
	frame& here = frames.back();
	if(here.wordsToPattern > 0 || here.pattern != casePattern::none) {
		noteWordOfCase(word);
	} else if(here.isNamingFunction) {
		here.isNamingFunction = false;
	} else if(here.isAtProgram) {
		here.isNamingFunction = word == "function";
		// time takes a -p.
		here.isAtProgram = here.isNamingFunction || isReserved(word) || word == "-p";
		if(word == "case") {
			here.openCases++;
			here.wordsToPattern = 2;
		}
		if(word == "esac" && here.openCases > 0) here.openCases--;
	}
}

void bashScanner::noteWordOfCase(std::string_view word) {
	frame& here = frames.back();
	if(here.wordsToPattern > 0) {
		here.wordsToPattern--;
		if(here.wordsToPattern == 0) here.pattern = casePattern::starting;
	} else if(here.pattern == casePattern::starting && word == "esac") {
		here.pattern = casePattern::none;
		here.openCases--;
	} else {
		here.pattern = casePattern::begun;
	}
}

void bashScanner::endCall() {
	endWord();
	frame& here = frames.back();
	if(!here.call) return;
	parts.calls[*here.call].range.end = at;
	parts.calls[*here.call].isWhole = true;
	here.lastCall = here.call;
	here.call.reset();
	here.current = {};
	here.isAtProgram = true;
	here.isNamingFunction = false;
	here.target = redirection::none;
}

// At a ;, which in a case may be that of ;; or ;& and has another pattern follow.
void bashScanner::endClause() {
	endCall();
	endPipeline();
	const bool isOfCase = frames.back().openCases > 0 && isOneOf(following(), ";&") && following() != 0;
	pass(1);
	if(!isOfCase) return;
	frames.back().pattern = casePattern::starting;
	pass(1);
}

void bashScanner::endPipeline() {
	frames.back().lastCall.reset();
	frames.back().isAfterPipe = false;
}

// A line that ends in a | goes on. The here-docs of a line outside of the $(...) it is in begin at places that differ
// from one version of bash to another.
void bashScanner::endLine() {
	endCall();
	if(!frames.back().isAfterPipe) endPipeline();
	pass(1);
	if(pendingCount > pending.back().size()) {
		isLost = true;
		return;
	}
	readHereDocTexts();
}

void bashScanner::readAmpersand() {
	if(following() == '>') {
		endWord();
		beginRedirection(redirection::writing);
		pass(2);
		if(at < limit && text[at] == '>') pass(1);
		return;
	}
	const bool isDouble = following() == '&';
	endCall();
	endPipeline();
	pass(1);
	if(isDouble) pass(1);
}

void bashScanner::readBar() {
	const char next = following();
	endCall();
	if(next == '|') {
		endPipeline();
	} else {
		frames.back().isAfterPipe = true;
	}
	pass(1);
	if(next == '|' || next == '&') pass(1);
}

void bashScanner::readAngle() {
	const char next = following();
	if(next == '(') {
		beginWord();
		openRun(2);
		return;
	}
	frame& here = frames.back();
	// The number of a file it redirects is no word.
	if(here.wordStart && isNumber(text.substr(*here.wordStart, at - *here.wordStart))) here.wordStart.reset();
	endWord();
	const bool isHereString = text[at] == '<' && next == '<' && following(2) == '<';
	if(text[at] == '<' && next == '<' && !isHereString) {
		readHereDocOpener();
		return;
	}
	redirection kind = redirection::reading;
	if(text[at] == '>' || next == '>') kind = redirection::writing;
	if(text[at] == '>' && next == '&') kind = redirection::duplicating;
	beginRedirection(kind);
	pass(1);
	if(isHereString) {
		pass(2);
	} else if(next == '>' || next == '&' || next == '|') {
		pass(1);
	}
}

void bashScanner::beginRedirection(redirection kind) {
	beginCall();
	if(kind != redirection::reading) parts.calls[*frames.back().call].isWritingFile = true;
	frames.back().target = kind;
}

void bashScanner::readHereDocOpener() {
	beginCall();
	hereDoc opened;
	opened.call = *frames.back().call;
	opened.opener.start = at;
	pass(2);
	if(at < limit && text[at] == '-') {
		opened.allowsTabs = true;
		pass(1);
	}
	while(at < limit && isBlank(text[at])) pass(1);
	if(!readHereDocWord(opened)) {
		isLost = true;
		return;
	}
	opened.opener.end = at;
	const std::size_t index = parts.hereDocs.size();
	parts.hereDocs.push_back(opened);
	parts.calls[opened.call].hereDocs.push_back(index);
	pending.back().push_back(index);
	pendingCount++;
}

// Takes the quotes off, as bash does, and expands nothing. False for a word it cannot tell the end of.
bool bashScanner::readHereDocWord(hereDoc& opened) {
	const std::size_t start = at;
	while(at < limit && !endsWord(text[at])) {
		const char letter = text[at];
		opened.isOneQuotedText = false;
		if(letter == '`' || (letter == '#' && at == start)) return false;
		if(letter == '$' && isOneOf(following(), "({[")) return false;
		if(letter == '\\') {
			if(following() != '\n') {
				opened.isQuoted = true;
				opened.word += following();
			}
			pass(2);
		} else if(letter == '$' && isOneOf(following(), "'\"")) {
			pass(1);
		} else if(letter == '\'' || letter == '"') {
			const std::size_t closing = text.find(letter, at + 1);
			if(closing >= limit) return false;
			const std::string_view quoted = text.substr(at + 1, closing - at - 1);
			if(quoted.find_first_of("\n\\") != std::string_view::npos) return false;
			opened.isQuoted = true;
			opened.isOneQuotedText = at == start;
			opened.word += quoted;
			at = closing + 1;
		} else {
			opened.word += letter;
			pass(1);
		}
	}
	return at > start;
}

void bashScanner::readHereDocTexts() {
	for(const std::size_t index : pending.back()) findTextOf(parts.hereDocs[index]);
	pendingCount -= pending.back().size();
	pending.back().clear();
}

// Goes behind it, which for one that never ends is the end of all. The word that ends it may stand on several lines, of
// which each but the last ends in a backslash.
void bashScanner::findTextOf(hereDoc& opened) {
	opened.text.start = at;
	std::string joined;
	std::size_t start = at;
	while(at < limit) {
		const std::size_t end = std::min(text.find('\n', at), limit);
		std::string_view line = text.substr(at, end - at);
		if(opened.allowsTabs && at == start) line.remove_prefix(std::min(line.find_first_not_of('\t'), line.size()));
		at = std::min(end + 1, limit);
		if(!opened.isQuoted && isJoinedToNext(line)) {
			joined += line.substr(0, line.size() - 1);
			continue;
		}
		joined += line;
		if(joined == opened.word) {
			opened.isEnded = true;
			opened.text.end = start;
			opened.next = at;
			return;
		}
		joined.clear();
		start = at;
	}
	opened.text.end = at;
}
