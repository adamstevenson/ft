#include "heldNames.h"

void heldNames::add(const archiveEntry& entry) {
	names.insert(text::trimLeft(entry.name, "/"));
	// The folder an absolute name starts from.
	if(text::startsWith(entry.name, "/")) names.insert("");
}

bool heldNames::contains(const std::string& name) const {
	if(names.contains(name)) return true;
	const std::string folder = name + "/";
	const auto below = names.lower_bound(folder);
	return below != names.end() && text::startsWith(*below, folder);
}
