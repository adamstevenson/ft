#pragma once
#include "argParser.h"
#include "textReplacer.h"

// The run ft replace and ft rereplace share, at constant memory: every file with a match is streamed to a temporary
// file, and only when the counts are right and every result parses are they all put in place.
class streamReplaceEngine {
public:
	static void run(const Strings& given, const flagValues& flags, textReplacer& replacer);
};
