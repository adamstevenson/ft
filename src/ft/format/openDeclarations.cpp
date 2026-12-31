#include "openDeclarations.h"

#include <iterator>

namespace {
	// A line that starts with one of these goes on with the line before it: a return type, a chained call, a sum.
	const std::string CONTINUING = "?:.,)=&|+";
	// The same for JavaScript once a } has closed. In a style sheet . and : would start the next block.
	const std::string CONTINUING_BODY = "?:.&|";

	// Not after a name, which a [ indexes, and not after another [, which starts an attribute.
	bool mayPrecedeLambda(char character) {
		return !text::isWordByte(character) && !text::contains(")]>[", std::string_view(&character, 1));
	}
}

std::size_t codeLines::after(std::size_t index) {
	if(next > index) return next;
	next = index + 1;
	const std::size_t lineCount = lines.size();
	while(next < lineCount) {
		const std::string_view line = lines[next];
		if(!lineShape::isBlank(line) && !reader.startsComment(line, lineShape::indentOf(line))) break;
		next++;
	}
	return next;
}

std::size_t codeLines::lastOfMacro(std::size_t index) {
	if(macroEnd > index) return macroEnd;
	codeReader macro(lexis);
	const std::size_t lineCount = lines.size();
	for(macroEnd = index; macroEnd + 1 < lineCount; macroEnd++) {
		macro.readLine(lines[macroEnd], [](char, std::size_t) {});
		if(!lines[macroEnd].ends_with('\\') && !macro.isInBlockComment()) break;
	}
	return macroEnd;
}

// The documentation itself is not read: a quote in its words opens no text.
bool codeLines::isInPod(std::size_t index) {
	for(; readCount < index; readCount++) {
		const std::string_view line = lines[readCount];
		if(isPodOpen) {
			isPodOpen = !codeReader::endsPod(line);
		} else if(!fromTop.isAwayFromCode() && codeReader::startsPod(line)) {
			isPodOpen = true;
		} else {
			fromTop.readLine(line, [](char, std::size_t) {});
		}
	}
	return isPodOpen;
}

void initializerReader::take(char character) {
	const bool opensValue = isReading && (parentheses > 0 || text::isWordByte(last) || last == '>');
	const bool opensLambda = isReading && lambdaBraces == 0 && endsLambdaHeader(character, last);
	last = character;
	// Statements stand in a body: the : was that of a class whose template arguments have parentheses. Those of a
	// lambda stand in a value.
	if(valueBraces > 0 && parentheses == 0 && lambdaBraces == 0 && character == ';') *this = {};
	if(valueBraces > 0 || (character == '{' && opensValue)) {
		readValue(character, opensLambda);
	} else if(character == '{' || character == '}' || character == ';') {
		*this = {};
		last = character;
	} else if(character == '(') {
		parentheses++;
	} else if(character == ')') {
		parentheses--;
		if(parentheses == 0) hasParameters = true;
	} else if(parentheses == 0) {
		readName(character);
	}
}

void initializerReader::readValue(char character, bool opensLambda) {
	if(character == '{') valueBraces++;
	if(character == '}') valueBraces--;
	if(opensLambda) lambdaBraces = valueBraces;
	if(valueBraces < lambdaBraces) lambdaBraces = 0;
}

bool initializerReader::endsLambdaHeader(char character, char before) {
	if(character == '[' && !isInLambdaHeader && mayPrecedeLambda(before)) {
		isInLambdaHeader = true;
		headerBrackets = 1;
		return false;
	}
	if(!isInLambdaHeader) return false;
	if(character == '(' || character == '[') headerBrackets++;
	if(character == ')' || character == ']') headerBrackets--;
	const bool isAttribute = character == '[' && before == '[';
	const bool isBody = character == '{' && headerBrackets == 0;
	if(isAttribute || isBody || character == ';' || headerBrackets < 0) isInLambdaHeader = false;
	return isBody;
}

void initializerReader::readName(char character) {
	if(character == ':') {
		colons++;
		return;
	}
	if(colons % 2 == 1 && hasParameters) isReading = true;
	colons = 0;
}

void openDeclarations::open(codeReader& reader, std::size_t place) {
	const std::size_t first = (*found)[place].first;
	const std::string_view line = (*lines)[first];
	if(lexis->hasPreprocessor && lineShape::firstOf(line) == '#') {
		(*found)[place] = {first, code->lastOfMacro(first), ""};
	} else {
		level& own = levels[braces];
		own.withoutBody[{own.parentheses, lineShape::indentOf(line)}].push_back(place);
	}
	if(lexis->isPerl && code->isInPod(first)) reader.startInPod();
	readLine(reader, first);
}

void openDeclarations::readLine(codeReader& reader, std::size_t index) {
	if(lexis->hasPreprocessor && !reader.isAwayFromCode() && passedOver.hold((*lines)[index])) return;
	reader.readLine((*lines)[index], [this](char character, std::size_t) { take(character); });
	if(!reader.isInText()) endAfter(index);
}

void openDeclarations::take(char character) {
	if(lexis->hasInitializers) header.take(character);
	if(character == '{') {
		if(!header.isInValue()) giveBodies();
		braces++;
	} else if(character == '}') {
		braces--;
	} else if(character == '(' || character == '[') {
		count(1);
	} else if(character == ')' || character == ']') {
		count(-1);
	} else if(character == '>' && last == '=') {
		forgetParameters();
	}
	last = character;
}

void openDeclarations::count(long long parentheses) {
	for(auto level = levels.lower_bound(braces); level != levels.end(); ++level) {
		level->second.parentheses += parentheses;
	}
}

void openDeclarations::giveBodies() {
	for(auto level = levels.lower_bound(braces); level != levels.end(); ++level) {
		auto& [parentheses, withoutBody, withBody] = level->second;
		while(!withoutBody.empty()) move(withoutBody, withoutBody.begin(), withBody);
	}
}

// Before an arrow the braces were those of parameters taken apart, ({a, b}) =>, and the body is still to come.
void openDeclarations::forgetParameters() {
	for(auto level = levels.lower_bound(braces); level != levels.end(); ++level) {
		auto& [parentheses, withoutBody, withBody] = level->second;
		auto known = withBody.lower_bound({parentheses, 0});
		while(known != withBody.end() && known->first.first == parentheses) move(withBody, known++, withoutBody);
	}
}

void openDeclarations::move(placesByStart& from, placesByStart::iterator which, placesByStart& to) {
	std::vector<std::size_t>& places = to[which->first];
	places.insert(places.end(), which->second.begin(), which->second.end());
	from.erase(which);
}

void openDeclarations::endAfter(std::size_t index) {
	auto level = levels.lower_bound(braces);
	while(level != levels.end()) {
		auto& [parentheses, withoutBody, withBody] = level->second;
		endAmong(withoutBody, parentheses, false, index);
		endAmong(withBody, parentheses, true, index);
		if(withoutBody.empty() && withBody.empty()) {
			level = levels.erase(level);
		} else {
			++level;
		}
	}
}

void openDeclarations::endAmong(placesByStart& places, long long parentheses, bool haveBody, std::size_t index) {
	auto closed = places.lower_bound({parentheses, 0});
	while(closed != places.end()) {
		if(isCarriedOn(index, haveBody, closed->first.second)) {
			++closed;
			continue;
		}
		for(const std::size_t place : closed->second) (*found)[place] = {(*found)[place].first, index, ""};
		closed = places.erase(closed);
	}
}

bool openDeclarations::isCarriedOn(std::size_t index, bool hasBody, std::size_t indent) const {
	if(last == ';' || (hasBody && last == ',')) return false;
	const std::size_t next = code->after(index);
	if(next >= lines->size()) return false;
	const std::string_view line = (*lines)[next];
	const char first = lineShape::firstOf(line);
	if(lexis->carriers.find(last) != std::string::npos) return true;
	if(hasBody && lexis->isJavascript && CONTINUING_BODY.find(first) != std::string::npos) return true;
	if(last == '}' && !header.isInList()) return false;
	if(first == '{') return true;
	if(hasBody) return false;
	// Rust sets the bounds of a header's types on lines of their own, at its edge.
	if(lexis->hasLifetimes && lineShape::startsWithWord(line, "where")) return true;
	return lineShape::indentOf(line) > indent || CONTINUING.find(first) != std::string::npos;
}

void openDeclarations::join(const openDeclarations& other) {
	for(const auto& [inside, theirs] : other.levels) {
		level& own = levels[inside - other.braces + braces];
		const long long shift = own.parentheses - theirs.parentheses;
		const auto add = [shift](const placesByStart& from, placesByStart& to) {
			for(const auto& [start, places] : from) {
				std::vector<std::size_t>& known = to[{start.first + shift, start.second}];
				known.insert(known.end(), places.begin(), places.end());
			}
		};
		add(theirs.withoutBody, own.withoutBody);
		add(theirs.withBody, own.withBody);
	}
}
