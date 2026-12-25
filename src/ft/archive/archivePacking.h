#pragma once
#include "text.h"

#include <string>

// ft archive create: each source is packed under its own name. An existing archive is replaced only when forced, and
// an archive inside a folder it packs is refused, since it would pack itself.
class archivePacking {
public:
	// The exit code.
	static int run(const std::string& archive, const Strings& sources, bool isForced);
};
