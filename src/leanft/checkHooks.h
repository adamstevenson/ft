#pragma once
#include "hook.h"
#include "projectCheck.h"

#include <memory>
#include <string>

// The two hooks of leanft, both of which run the project's check: a file of the project or a command line.
namespace checkHooks {
	// After an edit: runs it and hands the model what failed.
	std::unique_ptr<hook> autoCheck(const std::string& given,
		projectCheck::rights allowed = projectCheck::rights::ITS_OWN);
	// When a turn is about to end: holds it while the check fails, a few times a session.
	std::unique_ptr<hook> doneGate(const std::string& given,
		projectCheck::rights allowed = projectCheck::rights::ITS_OWN);
}
