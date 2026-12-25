#pragma once
#include "byteStream.h"
#include "freePlace.h"
#include "temporaryFile.h"

#include <string>
#include <string_view>
#include <sys/types.h>

// A file made beside the path whose place it is to take, and put there by a rename: no reader sees half of it, and a
// failure leaves what is there as it is. Every call answers whether it succeeded, the reason in files::lastProblem().
class replacementFile {
public:
	explicit replacementFile(const std::string& target, standingFile standing = standingFile::replaced);

	// '' when the folder takes no new file.
	const std::string& path() const { return file.path(); }
	bool append(std::string_view bytes) const;
	bool append(byteStream& content) const;
	bool copyFrom(const std::string& source) const;
	// Puts it in place with this mode, less a setuid or setgid bit that would then serve another owner or group
	// than that of the file it replaces.
	bool install(mode_t mode);
	// Puts a symlink in place instead of the file.
	bool installLink(const std::string& leadingTo);

private:
	mode_t allowed(mode_t mode) const;
	bool takePlace();

	std::string target;
	standingFile standing;
	temporaryFile file;
};
