#include "claudeKeys.h"

#include "process.h"
#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {
	const Strings KEYS = {"ANTHROPIC_API_KEY", "ANTHROPIC_AUTH_TOKEN", "CLAUDE_CODE_OAUTH_TOKEN"};
}

void claudeKeys::forget() {
	for(const std::string& name : KEYS) {
		char* const value = ::getenv(name.c_str());
		if(value == nullptr) continue;
		std::fill_n(value, std::strlen(value), '\0');
		::unsetenv(name.c_str());
	}
}

Json claudeKeys::emptied() {
	Json emptied = Json::object();
	for(const std::string& name : KEYS) {
		if(!process::environmentValue(name).empty()) emptied[name] = "";
	}
	return emptied;
}
