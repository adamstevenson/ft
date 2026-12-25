#pragma once
#include "argParser.h"
#include "ftCommand.h"

// The arguments of a command that takes nothing but flags.
class flagsOnly {
public:
	// Any other word is refused with the command's usage: ignored, a pid without its --pid would get the answer for
	// another process.
	static flagValues of(const ftCommand& command, const Strings& arguments);
};
