#pragma once
#include "json.h"

#include <string>

// JSON as a program in JavaScript writes it, which Claude Code is. A text that was cut inside a character pair has half
// of the pair in it as an escape, and that is no strict JSON.
namespace javaScriptJson {
	// Such a half is read as U+FFFD.
	Json::Parsed parse(const std::string& text);
}
