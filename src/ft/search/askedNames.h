#pragma once
#include "text.h"

#include <set>
#include <string>

// The file names a search asks for by its globs. A glob for an extension alone asks for the whole format: *.ts for
// TypeScript, which .tsx files hold too.
class askedNames {
public:
	// No globs ask for every name.
	explicit askedNames(const Strings& globs);

	bool holds(const std::string& name) const;

private:
	Strings globs;
	// Of the formats asked for, in lower case.
	std::set<std::string> extensions;
};
