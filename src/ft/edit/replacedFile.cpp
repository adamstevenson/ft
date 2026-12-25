#include "replacedFile.h"

#include "accessList.h"
#include "fileAttributes.h"
#include "files.h"
#include "pathKind.h"
#include "shownPath.h"
#include "wording.h"

#include <unistd.h>

namespace {
	std::optional<struct stat> fileStatus(const std::string& path) {
		std::optional<struct stat> status = files::linkStatus(path);
		if(status && !pathKind::isFile(*status)) status.reset();
		return status;
	}

	std::string ownerOf(const struct stat& status) {
		return fileAttributes::userName(status.st_uid) + ":" + fileAttributes::groupName(status.st_gid);
	}
}

replacedFile::replacedFile(const std::string& path, const std::string& name)
	: path(path), name(name), status(fileStatus(path)) {}

mode_t replacedFile::mode() const {
	return pathKind::modeOf(*status);
}

// The mode comes last, as a new owner clears setuid.
bool replacedFile::giveWayTo(replacementFile& successor, mode_t mode) const {
	if(exists() && !handOverTo(successor.path())) return false;
	return successor.install(mode);
}

bool replacedFile::handOverTo(const std::string& successor) const {
	const std::optional<struct stat> own = files::status(successor);
	if(own && (own->st_uid != status->st_uid || own->st_gid != status->st_gid)) {
		// Whoever may not give the file away may still give it to another of their groups; changeNote() tells of the rest.
		[[maybe_unused]] const bool isGiven = ::chown(successor.c_str(), status->st_uid, status->st_gid) == 0
			|| ::chown(successor.c_str(), static_cast<uid_t>(-1), status->st_gid) == 0;
	}
	return accessList::copy(path, successor);
}

std::string replacedFile::changeNote() const {
	const std::string names = otherNamesNote();
	const std::string owner = ownerNote();
	if(names.empty() || owner.empty()) return names + owner;
	return names + "; " + owner;
}

std::string replacedFile::otherNamesNote() const {
	if(status->st_nlink < 2) return "";
	const long long others = static_cast<long long>(status->st_nlink) - 1;
	std::string keep = " keep";
	if(others == 1) keep += "s";
	return quantity::of(others, "other name", "other names") + " (hard links) of " + shownPath::of(name) + keep
		+ " the old content";
}

std::string replacedFile::ownerNote() const {
	if(!exists()) return "";
	const std::optional<struct stat> now = files::status(path);
	if(!now || (now->st_uid == status->st_uid && now->st_gid == status->st_gid)) return "";
	return shownPath::of(name) + " belonged to " + ownerOf(*status) + " and now belongs to " + ownerOf(*now)
		+ ", as only root can give a file to another owner";
}
