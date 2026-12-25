#include "callerFolder.h"

#include "files.h"
#include "shownPath.h"

std::string callerFolder::path() {
	if(shownPath::isBaseRoot()) return "/";
	if(!shownPath::base().empty()) return shownPath::base();
	return files::currentFolder();
}
