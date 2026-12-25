#include "prettyJson.h"

#include "jsonShape.h"

namespace {
	constexpr std::size_t INDENTATION = 4;
}

prettyJson::container::container(jsonValue value) : isObject(value.isObject()) {
	entries.reserve(value.size());
	if(isObject) {
		value.eachField([this](std::string_view key, jsonValue field) { entries.emplace_back(key, field); });
	} else {
		value.eachItem([this](jsonValue item) { entries.emplace_back("", item); });
	}
}

prettyJson::prettyJson(jsonValue value, std::size_t mostLines) : mostLines(mostLines) {
	begin(value);
	while(!unfinished.empty()) goOn();
	written += '\n';
}

std::size_t prettyJson::linesLeftOut() const {
	if(isShown()) return 0;
	return lines - mostLines;
}

void prettyJson::begin(jsonValue value) {
	if(value.size() > 0) {
		unfinished.emplace_back(value);
		if(value.isObject()) {
			add("{");
		} else {
			add("[");
		}
	} else if(isShown()) {
		add(jsonShape::encoded(value.copy()));
	}
}

void prettyJson::goOn() {
	container& innermost = unfinished.back();
	if(innermost.passed == innermost.entries.size()) {
		std::string_view end = "]";
		if(innermost.isObject) end = "}";
		unfinished.pop_back();
		breakLine();
		add(end);
		return;
	}
	if(innermost.passed > 0) add(",");
	breakLine();
	const auto [key, value] = innermost.entries[innermost.passed++];
	if(innermost.isObject && isShown()) add(jsonShape::encoded(std::string(key)) + ": ");
	begin(value);
}

void prettyJson::breakLine() {
	lines++;
	if(!isShown()) return;
	written += '\n';
	written.append(unfinished.size() * INDENTATION, ' ');
}

void prettyJson::add(std::string_view text) {
	if(isShown()) written += text;
}
