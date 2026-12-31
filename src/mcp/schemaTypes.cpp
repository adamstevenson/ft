#include "schemaTypes.h"

#include "givenValue.h"
#include "regex.h"
#include "text.h"
#include "wording.h"

#include <cmath>

namespace {
	// The most a refusal shows of a value it refuses.
	constexpr std::size_t VALUE_CLIP = 120;
	const std::string WHOLE_NUMBER = "~^\\s*[+-]?\\d+\\s*$~";
	const std::string REAL_NUMBER = "~^\\s*[+-]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][+-]?\\d+)?\\s*$~";

	bool takesScalarList(const Json& property) {
		if(property["type"] != Json("array")) return false;
		const Json& items = property["items"]["type"];
		return items.isNull() || text::isOneOf(items.text(), {"string", "integer", "number"});
	}

	// The list that a text such as '["a.txt", "b.txt"]' holds when it is a JSON list of plain values, else null.
	Json listIn(const Json& value) {
		if(!value.isText() || !text::startsWith(text::trim(value.text()), "[")) return {};
		const Json list = Json::parse(value.text()).value;
		if(!list.isList()) return {};
		for(const Json& item : list.items()) {
			if(item.isNull() || givenValue::isGroup(item)) return {};
		}
		return list;
	}

	// Null for a value that is neither.
	Json trueOrFalse(const Json& given) {
		if(given.isBool()) return given;
		if(!given.isText() && !given.isInteger()) return {};
		const std::string word = text::lower(text::trim(given.text()));
		if(word == "true" || word == "1") return true;
		if(word == "false" || word == "0") return false;
		return {};
	}

	// Null for a value that is no number.
	Json number(const Json& given) {
		if(given.isNumber()) return given;
		if(!given.isText()) return {};
		if(regex::matches(WHOLE_NUMBER, given.text())) return given.integer();
		if(regex::matches(REAL_NUMBER, given.text())) return given.real();
		return {};
	}

	// 2.0 and 1e3 as 2 and 1000, one past every whole number as the largest; null for a number that has a fraction.
	Json withoutFraction(const Json& number) {
		if(!number.isReal()) return number;
		if(number.real() != std::trunc(number.real())) return {};
		return number.integer();
	}

	// "limit is a number, not "5m"".
	std::string problemWords(const std::string& name, const std::string& expected, const Json& given) {
		return name + " is " + expected + ", not " + utf8Text::clipped(given.plain(), VALUE_CLIP);
	}
}

void schemaTypes::readLists(Json& arguments, const Json& properties) {
	for(auto& [name, value] : arguments.fields()) {
		if(!takesScalarList(properties[name])) continue;
		const Json listed = listIn(value);
		if(!listed.isNull()) {
			value = listed;
		} else if(value == Json("")) {
			value = Json::list();
		} else if(value.isText() || value.isNumber()) {
			value = Json::list({value});
		}
	}
}

std::string schemaTypes::readScalars(Json& arguments, const Json& properties) {
	std::string problem;
	for(const std::string& name : givenValue::keys(arguments)) {
		const std::string type = properties[name]["type"].text();
		if(type == "string" && problem.empty() && std::as_const(arguments)[name] == Json(true)) {
			problem = givenValue::booleanRefusal(name, true);
		}
		const bool isSwitch = type == "boolean";
		if(!isSwitch && type != "integer" && type != "number") continue;
		const Json given = std::as_const(arguments)[name];
		if(given.isNull()) continue;
		if(given == Json("")) {
			arguments.fields().erase(name);
			continue;
		}
		Json read = number(given);
		std::string expected = "a number";
		if(isSwitch) {
			read = trueOrFalse(given);
			expected = "true or false";
		} else if(type == "integer" && !read.isNull()) {
			read = withoutFraction(read);
			expected = "a whole number";
		}
		if(!read.isNull()) {
			arguments[name] = read;
		} else if(problem.empty()) {
			problem = problemWords(name, expected, given);
		}
	}
	return problem;
}

std::string schemaTypes::unknownChoice(const Json& arguments, const Json& properties) {
	for(const auto& [name, given] : arguments.fields()) {
		const Strings choices = properties[name]["enum"].texts();
		if(choices.empty() || !given.isText() || given.text().empty() || text::isOneOf(given.text(), choices)) continue;
		return problemWords(name, text::join(" or ", choices), given);
	}
	return "";
}
