#include "unreadableFolder.h"

#include "fileAttributes.h"
#include "files.h"
#include "pathKind.h"
#include "shownPath.h"
#include "wording.h"

#include <unistd.h>

namespace {
	const std::string ALL_ACCESS = "listed, entered";

	// "0311", or "0700, owned by root" for a folder of another user.
	std::string modeOf(const std::string& folder) {
		const std::optional<struct stat> status = files::status(folder);
		if(!status) return "unknown";
		const std::string mode = text::format("%04o", static_cast<unsigned>(pathKind::modeOf(*status)));
		if(status->st_uid == ::geteuid()) return mode;
		return mode + ", owned by " + fileAttributes::userName(status->st_uid);
	}
}

std::string unreadableFolder::listed(const Strings& folders) {
	Strings named;
	for(const std::string& folder : folders) {
		std::string access = accessWords(folder);
		if(access == ALL_ACCESS) access = "refused by the system all the same, as in a sandbox";
		if(!access.empty()) access = ": " + access;
		named.push_back(shownPath::of(text::trimRight(folder, "/")) + "/ (mode " + modeOf(folder) + access + ")");
	}
	return briefList::of(named);
}

bool unreadableFolder::canEnter(const std::string& folder) {
	return files::isExecutable(folder);
}

std::string unreadableFolder::accessWords(const std::string& folder) {
	if(!files::exists(folder)) return "";
	std::string entered = "not entered";
	if(canEnter(folder)) entered = "entered";
	// Asked of the permissions alone: files::isReadable() opens the folder, which a sandbox can refuse all the same.
	if(::access(folder.c_str(), R_OK) == 0) return "listed, " + entered;
	return entered + ", not listed";
}
