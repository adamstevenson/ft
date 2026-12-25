#pragma once
#include "text.h"

#include <string>

// The paths a command asks about, as real paths: exactly those, or those and everything under them.
// No paths at all covers every path.
class pathScope {
public:
	static pathScope exactly(const Strings& paths) { return pathScope(paths, false); }
	static pathScope under(const Strings& paths) { return pathScope(paths, true); }

	bool covers(const std::string& path) const;
	// "app.log", or "anything under logs/" when the scope reaches below its paths. A link is named with
	// where it leads, since that real path is what the scope covers: "current (a link to releases/v2)".
	std::string described() const;
	bool isEverything() const { return roots.empty(); }

private:
	Strings given;
	Strings roots;
	bool andBelow;

	pathScope(const Strings& paths, bool andBelow);
};
