#include "freePlace.h"

#include "files.h"
#include "fileTree.h"

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

namespace {
	bool isRenamedInOneStep([[maybe_unused]] const std::string& from, [[maybe_unused]] const std::string& to) {
#ifdef RENAME_NOREPLACE
		return ::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0;
#else
		errno = ENOSYS;
		return false;
#endif
	}

	bool refusedFor(int reason) {
		errno = reason;
		files::setSystemProblem();
		return false;
	}
}

bool freePlace::take(const std::string& from, const std::string& to) {
	if(isRenamedInOneStep(from, to)) return true;
	const int reason = errno;
	if(reason == EINVAL || reason == ENOSYS || reason == EOPNOTSUPP) return takeInSteps(from, to);
	return refusedFor(reason);
}

bool freePlace::takeInSteps(const std::string& from, const std::string& to) {
	if(!fileTree::isFolder(from)) {
		if(::linkat(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), 0) == 0) {
			if(::unlink(from.c_str()) == 0) return true;
			const int reason = errno;
			::unlink(to.c_str());
			return refusedFor(reason);
		}
		if(errno == EEXIST) return refusedFor(EEXIST);
	}
	if(fileTree::occupied(to)) return refusedFor(EEXIST);
	return files::rename(from, to);
}
