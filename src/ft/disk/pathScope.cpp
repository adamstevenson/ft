#include "pathScope.h"

#include "files.h"
#include "fileTree.h"
#include "shownPath.h"
#include "wording.h"

pathScope::pathScope(const Strings& paths, bool andBelow) : given(paths), andBelow(andBelow) {
	for(const std::string& path : paths) {
		const std::optional<std::string> real = files::resolved(path);
		roots.push_back(real.value_or(fileTree::located(path)));
	}
}

bool pathScope::covers(const std::string& path) const {
	if(roots.empty()) return true;
	for(const std::string& root : roots) {
		if(path == root || (andBelow && files::isInside(path, root))) return true;
	}
	return false;
}

std::string pathScope::described() const {
	Strings shown;
	for(std::size_t index = 0; index < given.size(); index++) {
		std::string words = shownPath::marked(given[index]);
		if(files::isLink(given[index])) words += " (a link to " + shownPath::of(roots[index]) + ")";
		shown.push_back(words);
	}
	if(andBelow) return "anything under " + briefList::of(shown);
	return briefList::of(shown);
}
