#include "batchScope.h"

#include "files.h"
#include "linkChain.h"

#include <algorithm>
#include <fnmatch.h>

namespace {
	// By name, by the path, or as the end of the path, so src/helpers.php scopes right however the file was named. It
	// is compared as text before it is tried as a glob, since brackets are also name characters: pages/[id]/index.tsx,
	// as a glob, would not match itself.
	bool matches(const std::string& filter, const std::string& path) {
		const std::string name = files::nameOf(path);
		if(filter == name || filter == path || text::endsWith(path, "/" + filter)) return true;
		const auto isGlobOf = [](const std::string& glob, const std::string& text) {
			return ::fnmatch(glob.c_str(), text.c_str(), 0) == 0; };
		return isGlobOf(filter, name) || isGlobOf(filter, path) || isGlobOf("*/" + filter, path);
	}
}

batchScope::batchScope(const Strings& paths) {
	for(const std::string& path : paths) {
		const std::string followed = linkChain::followed(path);
		files[path] = followed;
		names.insert({path, followed});
	}
}

bool batchScope::takes(const std::string& filter, const std::string& path) const {
	const auto file = files.find(path);
	if(file == files.end()) return false;
	if(filter.empty()) return true;
	const std::string& followed = file->second;
	if(names.contains(filter)) return filter == path || filter == followed;
	return matches(filter, path) || matches(filter, followed);
}

bool batchScope::takesAny(const std::string& filter) const {
	return std::ranges::any_of(files, [&](const auto& file) { return takes(filter, file.first); });
}
