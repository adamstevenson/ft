#include "temporaryFile.h"

#include "endingSignals.h"
#include "process.h"

#include <atomic>
#include <map>
#include <mutex>
#include <poll.h>
#include <unistd.h>

namespace {
	// Each file with the process that made it: a copy of this process has the list too, and the files are not its own.
	// Made before any signal is caught, as a handler may not allocate, and never destroyed, as one may come while the
	// program ends.
	std::map<std::string, pid_t>& listed = *new std::map<std::string, pid_t>;
	// How long the end of the process waits for a thread that changes the list, which takes it no time to speak of.
	constexpr int LONGEST_CHANGE_MILLISECONDS = 1000;
	std::atomic<bool> isChanging = false;
	// The process that removes its files to end, 0 for none. A copy made meanwhile is another one.
	std::atomic<pid_t> endingProcess = 0;

	// While it lives this thread may change the list. No other one does, and as a handler cannot take the mutex, it is
	// kept away in two ways: on this thread the ending signals are held, and on another it waits until this is over.
	class listChange {
	public:
		listChange() : alone(process::sharedState()) {
			isChanging = true;
			if(endingProcess != ::getpid()) return;
			isChanging = false;
			endingSignals::awaitEnd();
		}
		~listChange() { isChanging = false; }
		listChange(const listChange&) = delete;
		listChange& operator=(const listChange&) = delete;

	private:
		const std::lock_guard<std::recursive_mutex> alone;
		const endingSignals::held untilChanged;
	};
}

temporaryFile::temporaryFile(const std::string& prefix, const std::string& folder) {
	// No file is there before it is listed, as far as one who removes them all can see.
	const listChange untilListed;
	ownPath = files::newTemporary(folder, prefix);
	if(!ownPath.empty()) list();
}

temporaryFile::temporaryFile(const plannedPath& planned) : ownPath(planned.path) {
	const listChange untilListed;
	list();
}

temporaryFile temporaryFile::at(const std::string& path) {
	return temporaryFile(plannedPath{path});
}

temporaryFile::~temporaryFile() {
	if(ownPath.empty()) return;
	// Not through files, so files::lastProblem() still tells why the work failed.
	::unlink(ownPath.c_str());
	forget();
}

void temporaryFile::forget() {
	const listChange untilForgotten;
	listed.erase(ownPath);
	ownPath.clear();
}

void temporaryFile::removeAll() {
	const pid_t self = ::getpid();
	for(const auto& [path, maker] : listed) {
		if(maker == self) ::unlink(path.c_str());
	}
}

void temporaryFile::removeAllAndEnd(int signal) {
	endingProcess = ::getpid();
	for(int waited = 0; isChanging && waited < LONGEST_CHANGE_MILLISECONDS; waited++) ::poll(nullptr, 0, 1);
	removeAll();
	endingSignals::endBy(signal);
}

// The signals are caught for each file, as a copy of the server puts them back to ending it.
void temporaryFile::list() const {
	listed[ownPath] = ::getpid();
	endingSignals::catchWith(removeAllAndEnd);
}
