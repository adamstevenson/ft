#pragma once
#include "process.h"
#include "settingsFile.h"

#include <string>

// Where ft keeps what must outlast a call: $XDG_STATE_HOME/ft/<name>, ~/.local/state by default. It need not be
// there yet: who writes into it makes it.
class stateFolder {
public:
	static std::string of(const std::string& name) {
		std::string state = process::environmentValue("XDG_STATE_HOME");
		if(state.empty()) state = settingsFile::expanded("~/.local/state");
		return state + "/ft/" + name;
	}
};
