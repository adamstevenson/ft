#pragma once
#include "leanPiece.h"

#include <string>

// What a person should know of the pieces that are on: one that makes little sense without another, a session left
// without file tools, a check that has nothing to run.
namespace leanNotes {
	Strings on(const leanInstallation& installation, const std::vector<std::unique_ptr<leanPiece>>& pieces,
		const std::string& server);
}
