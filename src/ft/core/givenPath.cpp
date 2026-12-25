#include "givenPath.h"

#include "absentPaths.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "text.h"

std::string givenPath::tidy(const std::string& path) {
	std::string tidied = path;
	if(text::endsWith(path, "/.")) tidied.pop_back();
	tidied = text::trimRight(tidied, "/");
	if(tidied.empty() && text::startsWith(path, "/")) return "/";
	return tidied;
}

void givenPath::requireCreatable(const std::string& path) {
	fileTree::requireCreatableLength(path);
	std::string added = path;
	const std::string existing = fileTree::nearestExisting(path);
	if(files::isAtOrInside(path, existing)) added = path.substr(existing.size());
	if(!text::contains(added, "\n") && !text::contains(added, "<parameter")) return;
	fail("the new name '" + text::replace("\n", "\\n", text::trimLeft(added, "/")) + "' seems to have swallowed the "
		"parameter after it; nothing was created. Send the path alone, and each other parameter by itself");
}

std::string givenPath::under(const std::string& base, const std::string& path) {
	if(base.empty() || text::startsWith(path, "/")) return path;
	return text::trimRight(base, "/") + "/" + path;
}

std::string givenPath::existing(const std::string& path) {
	const std::string tidied = tidy(path);
	if(!fileTree::occupied(tidied)) fail(absentPaths::words({tidied}));
	return tidied;
}
