#include "givenValue.h"

#include "fail.h"
#include "givenPath.h"
#include "numbers.h"

#include <unordered_set>

namespace {
	// A real with every digit it was given with, of which Json::text() keeps 14.
	std::string written(const Json& value) {
		if(value.isReal()) return numbers::exact(value.real());
		return value.text();
	}

	std::string textOf(const Json& value, const std::string& label) {
		if(givenValue::isGroup(value)) fail(label + " must be text");
		if(value.isBool()) fail(givenValue::booleanRefusal(label, value));
		return written(value);
	}
}

bool givenValue::isGroup(const Json& value) {
	return value.isList() || value.isObject();
}

std::string givenValue::booleanRefusal(const std::string& name, const Json& value) {
	return name + " must be text, not " + value.plain();
}

std::string givenValue::text(const Json& arguments, const std::string& name) {
	return textOf(arguments[name], name);
}

std::string givenValue::base(const Json& arguments) {
	return givenPath::tidy(text(arguments, "base"));
}

Json::List givenValue::list(const Json& value) {
	if(value.isNull()) return {};
	if(value.isList()) return value.items();
	if(value.isObject()) return value.fields().values();
	return {value};
}

Strings givenValue::texts(const Json& arguments, const std::string& name) {
	const Json& given = arguments[name];
	if(given.isBool()) fail(booleanRefusal(name, given));
	Strings listed;
	for(const Json& item : list(given)) {
		listed.push_back(textOf(item, name + "[" + std::to_string(listed.size()) + "]"));
	}
	return listed;
}

Strings givenValue::texts(const Json& value) {
	Strings listed;
	for(const Json& item : list(value)) listed.push_back(written(item));
	return listed;
}

long long givenValue::integer(const Json& arguments, const std::string& name, long long fallback) {
	const Json& value = arguments[name];
	if(value.isNull()) return fallback;
	return value.integer();
}

double givenValue::real(const Json& arguments, const std::string& name, double fallback) {
	const Json& value = arguments[name];
	if(value.isNull()) return fallback;
	return value.real();
}

void givenValue::lendBase(Json& step, const Json& arguments) {
	const Json& outer = arguments["base"];
	if(outer.isNull()) return;
	const Json own = std::as_const(step)["base"];
	if(own.isNull() || own == Json("")) {
		step["base"] = outer;
	} else if(own.isText()) {
		step["base"] = givenPath::tidy(givenPath::under(outer.text(), own.text()));
	}
}

Strings givenValue::distinct(const Strings& texts) {
	std::unordered_set<std::string> seen;
	Strings kept;
	for(const std::string& text : texts) {
		if(seen.insert(text).second) kept.push_back(text);
	}
	return kept;
}

void givenValue::append(Strings& texts, const Strings& added) {
	texts.insert(texts.end(), added.begin(), added.end());
}

void givenValue::refuseNullBytes(const Strings& command) {
	for(const std::string& word : command) {
		if(word.find('\0') != text::npos) fail("the argument " + Json(word).plain() + " holds a null byte, so nothing ran");
	}
}

Strings givenValue::keys(const Json& object) {
	return object.fields().keys();
}
