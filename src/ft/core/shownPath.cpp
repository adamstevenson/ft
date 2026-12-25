#include "shownPath.h"

#include "files.h"
#include "fileTree.h"
#include "text.h"

namespace {
	std::string baseFolder;
	bool isRoot = false;
}

void shownPath::relativeTo(const std::string& folder) {
	baseFolder = text::trimRight(folder, "/");
	isRoot = baseFolder.empty() && !folder.empty();
}

const std::string& shownPath::base() {
	return baseFolder;
}

bool shownPath::isBaseRoot() {
	return isRoot;
}

std::string shownPath::of(const std::string& path) {
	return onOneLine(whole(path));
}

std::string shownPath::whole(const std::string& path) {
	return from(baseFolder, path);
}

std::string shownPath::from(const std::string& folder, const std::string& path) {
	if(folder.empty()) return path;
	if(path == folder) return ".";
	const std::string inside = files::below(folder, path);
	if(inside.empty()) return path;
	return inside;
}

std::string shownPath::onOneLine(const std::string& shown) {
	if(shown.find_first_of("\r\n") == text::npos) return shown;
	return text::replace("\r", "\\r", text::replace("\n", "\\n", shown));
}

std::string shownPath::marked(const std::string& path) {
	if(fileTree::isFolder(path)) return text::trimRight(of(path), "/") + "/";
	return of(path);
}
