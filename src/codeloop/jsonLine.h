#pragma once
#include "json.h"

#include <string>

// A value as one line without the line end. Output of tests and files need not be UTF-8, so what is not is replaced.
inline std::string jsonLine(const Json& value) {
	return value.encoded({.bareSlashes = true, .bareUnicode = true, .replacesInvalid = true}).value_or("{}");
}
