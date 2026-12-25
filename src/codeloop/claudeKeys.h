#pragma once
#include "json.h"

// The keys in the environment that Claude Code itself works with, which are not for the tools and the tests.
namespace claudeKeys {
	// Takes them out of the environment of this process, and wipes them from its memory there: the system shows other
	// programs, those in the sandbox included, the environment a process began with.
	void forget();
	// The ones that are there, each with an empty value for another program.
	Json emptied();
}
