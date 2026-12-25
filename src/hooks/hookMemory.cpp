#include "hookMemory.h"

#include "files.h"
#include "temporaryFile.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace {
	constexpr mode_t OWNER_ONLY = 0700;
	constexpr int MOST_ATTEMPTS = 1000;

	// The right to change a file, which one process at a time has. The lock is on a file beside it, as saving replaces
	// the file itself, and that one goes with the lock. A process that waited for it then asks again for a new one.
	// Where there can be no lock the work goes on without.
	class changeLock {
	public:
		explicit changeLock(const std::string& changed) : path(changed + ".lock") {
			for(int attempt = 0; attempt < MOST_ATTEMPTS && !isHeld; attempt++) {
				descriptor = ::open(path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
				if(descriptor < 0 || !isLocked()) return;
				isHeld = isStillThere();
				if(!isHeld) release();
			}
		}

		~changeLock() {
			if(isHeld) ::unlink(path.c_str());
			release();
		}

		changeLock(const changeLock&) = delete;
		changeLock& operator=(const changeLock&) = delete;

	private:
		std::string path;
		int descriptor = -1;
		bool isHeld = false;

		bool isLocked() const {
			int answer = ::flock(descriptor, LOCK_EX);
			while(answer != 0 && errno == EINTR) answer = ::flock(descriptor, LOCK_EX);
			return answer == 0;
		}

		bool isStillThere() const {
			struct stat own = {};
			const std::optional<struct stat> there = files::linkStatus(path);
			if(!there || ::fstat(descriptor, &own) != 0) return false;
			return own.st_ino == there->st_ino && own.st_dev == there->st_dev;
		}

		void release() {
			if(descriptor >= 0) ::close(descriptor);
			descriptor = -1;
		}
	};
}

hookMemory hookMemory::temporary(const std::string& kind, const std::string& session) {
	return hookMemory(files::temporaryFolder() + "/" + kind + "-" + session + ".json");
}

Json hookMemory::load() const {
	const Json state = Json::parse(files::read(path).value_or("")).value;
	if(state.isObject()) return state;
	return Json::object();
}

bool hookMemory::change(const std::function<void(Json& state)>& work) const {
	const std::string folder = files::folderOf(path);
	if(!files::isFolder(folder) && !files::makeFolder(folder, OWNER_ONLY, true) && !files::isFolder(folder)) {
		return false;
	}
	const changeLock untilSaved(path);
	Json state = load();
	work(state);
	return save(state);
}

bool hookMemory::save(const Json& state) const {
	temporaryFile written(files::nameOf(path) + ".", files::folderOf(path));
	const std::string bytes =
		state.encoded({.bareSlashes = true, .bareUnicode = true, .replacesInvalid = true}).value_or("");
	if(written.path().empty() || !files::write(written.path(), bytes)) return false;
	if(!files::rename(written.path(), path)) return false;
	written.forget();
	return true;
}

void hookMemory::forget() const {
	files::removeFile(path);
}
