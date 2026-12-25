#include "heldFile.h"

#include "fail.h"
#include "files.h"
#include "lockPatience.h"
#include "shownPath.h"

#include <cerrno>
#include <fcntl.h>

namespace {
	// How often a file that other edits keep replacing is locked anew.
	constexpr int MOST_LOCKS = 1000;
	constexpr double BETWEEN_TRIES = 0.005;

	bool isSameFile(const struct stat& one, const struct stat& other) {
		return one.st_dev == other.st_dev && one.st_ino == other.st_ino;
	}

	bool isSameTime(const struct timespec& one, const struct timespec& other) {
		return one.tv_sec == other.tv_sec && one.tv_nsec == other.tv_nsec;
	}
}

heldFile::heldFile(const std::string& path) : path(path) {
	lock();
	for(int locks = 1; locks < MOST_LOCKS && isReplaced(); locks++) lock();
	found = files::status(path);
}

// The lock belongs to the open file, so two edits in one program wait for each other too. It is of another kind than
// flock's, which one program may take on a file for each of its steps and would then wait for itself.
void heldFile::lock() {
	file.emplace(::open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC));
	struct flock wholeFile {};
	wholeFile.l_type = F_WRLCK;
	wholeFile.l_whence = SEEK_SET;
	while(::fcntl(file->get(), F_OFD_SETLK, &wholeFile) != 0) {
		const bool isTaken = errno == EAGAIN || errno == EACCES || errno == EINTR;
		if(!isTaken || !lockPatience::waits(BETWEEN_TRIES)) return;
	}
}

// The edit waited for has put a new file in the place of the one that is locked now.
bool heldFile::isReplaced() const {
	struct stat locked {};
	const std::optional<struct stat> current = files::status(path);
	return current && ::fstat(file->get(), &locked) == 0 && !isSameFile(locked, *current);
}

void heldFile::requireUnchanged() const {
	const std::optional<struct stat> now = files::status(path);
	if(now && found && isSameFile(*now, *found) && now->st_size == found->st_size
		&& isSameTime(now->st_mtim, found->st_mtim) && isSameTime(now->st_ctim, found->st_ctim)) {
		return;
	}
	fail(shownPath::of(path) + " was changed by another program while this edit was made; nothing was written to it."
		" Send the edit again, and it is made in the file as it is now");
}
