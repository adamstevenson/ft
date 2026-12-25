#pragma once
#include "json.h"

#include <string>
#include <string_view>

// JSON whose numbers keep the digits they are written with. Json holds a number as a long long or a double, so a long
// id, a long decimal or 1.50 would be written back as another text. Such a number is held as a marked text instead.
class exactNumbers {
public:
	static Json::Parsed parsed(std::string_view json);
	// What encoded() made of such a value, each marked text a number again.
	static std::string restored(std::string_view encoded);
	// A JSON document laid out over lines; any other text as it came.
	static std::string pretty(const std::string& text);

private:
	// The JSON text with a marked text in place of each number that Json would change.
	static std::string marked(std::string_view json);
};
