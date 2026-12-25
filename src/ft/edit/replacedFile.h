#pragma once
#include "replacementFile.h"

#include <optional>
#include <string>
#include <sys/stat.h>

// A file whose place another takes, as every edit does it. The new one is to be used by the same people, so the owner,
// the group and the access control list are the old one's.
class replacedFile {
public:
	// To be made while the file is still there. The name is what a note calls it.
	explicit replacedFile(const std::string& path) : replacedFile(path, path) {}
	replacedFile(const std::string& path, const std::string& name);

	// Whether a file is there; a link is none.
	bool exists() const { return status.has_value(); }
	mode_t mode() const;
	// Puts the successor in place, in the hands of the same people where a file is there. False when it cannot, or cannot
	// give the list, without which the mode would let others in; the reason is in files::lastProblem().
	bool giveWayTo(replacementFile& successor, mode_t mode) const;
	// What the change did beside the content, once it is made: other hard links keep the old one, and ownerNote(). '' for
	// neither.
	std::string changeNote() const;
	// That the file has another owner now, as only root can give one away. '' when it does not.
	std::string ownerNote() const;

private:
	std::string path;
	std::string name;
	std::optional<struct stat> status;

	bool handOverTo(const std::string& successor) const;
	std::string otherNamesNote() const;
};
