#include "fileVersion.h"

#include "files.h"

fileVersion::fileVersion(const std::string& path) : path(path), status(files::linkStatus(path)) {}

fileVersion fileVersion::of(const std::string& path) {
	return fileVersion(path);
}

bool fileVersion::isCurrent() const {
	const std::optional<struct stat> now = files::linkStatus(path);
	if(!now || !status) return !now && !status;
	return now->st_dev == status->st_dev && now->st_ino == status->st_ino && now->st_size == status->st_size
		&& now->st_mtim.tv_sec == status->st_mtim.tv_sec && now->st_mtim.tv_nsec == status->st_mtim.tv_nsec;
}
