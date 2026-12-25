#include "unreadFiles.h"

#include "ftReport.h"
#include "shownPath.h"
#include "wording.h"

void unreadFiles::add(const std::string& path, const std::string& reason) {
	const std::string shown = shownPath::of(path);
	if(described.empty()) first = shown + ": " + reason;
	described.push_back(shown + " (" + reason + ")");
}

std::string unreadFiles::clause() const {
	if(described.empty()) return "";
	return "; " + quantity::of(described.size(), "file", "files") + " could not be read";
}

void unreadFiles::writeNote() const {
	if(!described.empty()) ftReport::note("not hashed: " + briefList::of(described));
}
