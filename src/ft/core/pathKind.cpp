#include "pathKind.h"

#include "files.h"
#include "wording.h"

std::string pathKind::word(const struct stat& status) {
	if(isFile(status)) return "file";
	if(isFolder(status)) return "folder";
	if(isLink(status)) return "symlink";
	if(S_ISSOCK(status.st_mode)) return "socket";
	if(S_ISBLK(status.st_mode)) return "block device";
	if(S_ISCHR(status.st_mode)) return "character device";
	if(S_ISFIFO(status.st_mode)) return "named pipe";
	return "unknown";
}

std::string pathKind::phrase(const struct stat& status) {
	if(isFile(status)) return "a file of " + byteSize::exact(static_cast<long long>(status.st_size));
	return "a " + word(status);
}

std::string pathKind::of(const std::string& path) {
	const std::optional<struct stat> status = files::status(path);
	if(!status) return "nothing";
	return phrase(*status);
}
