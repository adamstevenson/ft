#include "overwrittenFile.h"

#include "files.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
	using outcome = overwrittenFile::outcome;

	outcome failedWith(outcome reached) {
		files::setSystemProblem();
		return reached;
	}

	// Whether the file has room for so many bytes, the reason in errno. A filesystem that cannot tell beforehand is
	// taken to have it.
	bool hasRoom(int descriptor, std::size_t size) {
		if(size == 0) return true;
		const int problem = ::posix_fallocate(descriptor, 0, static_cast<off_t>(size));
		errno = problem;
		return problem != ENOSPC && problem != EDQUOT && problem != EFBIG;
	}

	bool writeAll(int descriptor, std::string_view bytes) {
		while(!bytes.empty()) {
			const ssize_t written = ::write(descriptor, bytes.data(), bytes.size());
			if(written < 0 && errno == EINTR) continue;
			if(written < 0) return false;
			bytes.remove_prefix(static_cast<std::size_t>(written));
		}
		return true;
	}

	outcome overwrite(int descriptor, std::string_view bytes) {
		struct stat before;
		if(::fstat(descriptor, &before) != 0) return failedWith(outcome::KEPT);
		if(!hasRoom(descriptor, bytes.size())) {
			files::setSystemProblem();
			// The file may have grown before the room ran out.
			if(::ftruncate(descriptor, before.st_size) == 0) return outcome::KEPT;
			return outcome::BROKEN;
		}
		if(!writeAll(descriptor, bytes)) return failedWith(outcome::BROKEN);
		if(::ftruncate(descriptor, static_cast<off_t>(bytes.size())) != 0) return failedWith(outcome::BROKEN);
		return outcome::WRITTEN;
	}
}

overwrittenFile::outcome overwrittenFile::write(const std::string& path, std::string_view bytes) {
	const int descriptor = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
	if(descriptor < 0) return failedWith(outcome::KEPT);
	const outcome reached = overwrite(descriptor, bytes);
	const bool isClosed = ::close(descriptor) == 0;
	if(reached == outcome::WRITTEN && !isClosed) return failedWith(outcome::BROKEN);
	return reached;
}
