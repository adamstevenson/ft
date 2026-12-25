#include "timeBound.h"

#include "callerFolder.h"
#include "fail.h"
#include "files.h"
#include "givenPath.h"
#include "pastMoment.h"

namespace {
	bool isEarlier(const struct timespec& left, const struct timespec& right) {
		if(left.tv_sec != right.tv_sec) return left.tv_sec < right.tv_sec;
		return left.tv_nsec < right.tv_nsec;
	}
}

timeBound timeBound::from(const std::string& when, const std::string& flag) {
	if(when.empty()) fail(flag + " is empty: it takes a date, an age like 2h or 3d, or a file");
	const std::string folder = callerFolder::path();
	const std::optional<struct stat> file = files::status(givenPath::under(folder, when));
	if(file) return timeBound(file->st_mtim);
	// A server runs in a folder of its own, and pastMoment would take a file from there.
	if(files::exists(when)) fail(flag + " names " + when + ", which is not in " + folder);
	return timeBound({static_cast<time_t>(pastMoment::from(when, flag)), 0});
}

bool timeBound::isBefore(const struct stat& status) const {
	return isEarlier(moment, status.st_mtim);
}

bool timeBound::isAfter(const struct stat& status) const {
	return isEarlier(status.st_mtim, moment);
}
