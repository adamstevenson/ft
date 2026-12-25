#pragma once
#include "gitStates.h"

#include <string>
#include <unordered_map>

// The gitStates of each folder a call asks about, git run once for a folder however many of its files are named.
class gitStatesByFolder {
public:
	const gitStates& of(const std::string& folder) {
		const auto [known, isNew] = states.try_emplace(folder);
		if(isNew) known->second = gitStates::under(folder);
		return known->second;
	}

private:
	std::unordered_map<std::string, gitStates> states;
};
