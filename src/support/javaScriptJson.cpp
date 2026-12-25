#include "javaScriptJson.h"

#include "regex.h"

namespace {
	// A \u escape for one half of a character pair without its other half. Whole pairs and every other escape are
	// passed over.
	const std::string HALF_PAIR = R"re(~(?:\\ud[89ab][0-9a-f]{2}\\ud[c-f][0-9a-f]{2}|\\(?!ud[89a-f]).))re"
		R"re((*SKIP)(*FAIL)|\\ud[89a-f][0-9a-f]{2}~is)re";
	const std::string UNREADABLE_CHARACTER = "\\ufffd";
}

Json::Parsed javaScriptJson::parse(const std::string& text) {
	const Json::Parsed strict = Json::parse(text);
	if(strict.isValid()) return strict;
	const auto replaced = [](const regex::match&) { return UNREADABLE_CHARACTER; };
	return Json::parse(regex::replaceEach(HALF_PAIR, replaced, text));
}
