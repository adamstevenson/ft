#include "sparseCopy.h"

#include "allocatedSize.h"
#include "files.h"
#include "pathKind.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {
	constexpr std::size_t MOST_AT_ONCE = 256 * 1024;

	// A file open for the length of one copy.
	class openedFile {
	public:
		openedFile(const std::string& path, int flags) : descriptor(::open(path.c_str(), flags | O_CLOEXEC, 0666)) {}
		~openedFile() { close(); }
		openedFile(const openedFile&) = delete;
		openedFile& operator=(const openedFile&) = delete;

		int number() const { return descriptor; }
		// False when what was written did not reach the file, which some filesystems say only now.
		bool close() {
			const int opened = std::exchange(descriptor, -1);
			return opened < 0 || ::close(opened) == 0;
		}

	private:
		int descriptor;
	};

	bool writeAt(int target, const char* bytes, std::size_t length, off_t offset) {
		while(length > 0) {
			const ssize_t written = ::pwrite(target, bytes, length, offset);
			if(written < 0 && errno == EINTR) continue;
			if(written < 0) return false;
			bytes += written;
			length -= static_cast<std::size_t>(written);
			offset += written;
		}
		return true;
	}

	// A source cut short meanwhile ends the copy of the stretch without an error.
	bool copyStretch(int source, int target, off_t start, off_t end) {
		std::vector<char> bytes(std::min(MOST_AT_ONCE, static_cast<std::size_t>(end - start)));
		while(start < end) {
			const std::size_t wanted = std::min(bytes.size(), static_cast<std::size_t>(end - start));
			const ssize_t received = ::pread(source, bytes.data(), wanted, start);
			if(received < 0 && errno == EINTR) continue;
			if(received < 0) return false;
			if(received == 0) return true;
			if(!writeAt(target, bytes.data(), static_cast<std::size_t>(received), start)) return false;
			start += received;
		}
		return true;
	}

	bool copyData(int source, int target) {
		struct stat status = {};
		if(::fstat(source, &status) != 0) return false;
		off_t end = 0;
		while(true) {
			const off_t start = ::lseek(source, end, SEEK_DATA);
			// ENXIO: no data past the end of the last stretch.
			if(start < 0 && errno == ENXIO) break;
			if(start < 0) return false;
			end = ::lseek(source, start, SEEK_HOLE);
			if(end < 0 || !copyStretch(source, target, start, end)) return false;
		}
		return ::ftruncate(target, std::max(end, status.st_size)) == 0;
	}
}

bool sparseCopy::applies(const struct stat& status) {
	return pathKind::isFile(status) && allocatedSize::of(status) < static_cast<long long>(status.st_size);
}

bool sparseCopy::make(const std::string& from, const std::string& to) {
	const openedFile source(from, O_RDONLY);
	openedFile target(to, O_WRONLY | O_CREAT | O_TRUNC);
	const bool isOpen = source.number() >= 0 && target.number() >= 0;
	if(isOpen && copyData(source.number(), target.number()) && target.close()) return true;
	files::setSystemProblem();
	return false;
}
