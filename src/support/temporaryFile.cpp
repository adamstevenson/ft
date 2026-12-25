#include "temporaryFile.h"

#include "endingSignals.h"

#include <csignal>
#include <map>
#include <unistd.h>

namespace {
	// Each file with the process that made it: a copy of this process has the list too, and the files are not its own.
	// It changes only while the ending signals are held, and only one thread makes such files. Made before any signal
	// is caught, as a handler may not allocate, and never destroyed, as one may come while the program ends.
	std::map<std::string, pid_t>& listed = *new std::map<std::string, pid_t>;
}

temporaryFile::temporaryFile(const std::string& prefix, const std::string& folder) {
	const endingSignals::held untilListed;
	ownPath = files::newTemporary(folder, prefix);
	if(!ownPath.empty()) list();
}

temporaryFile::temporaryFile(const plannedPath& planned) : ownPath(planned.path) {
	const endingSignals::held untilListed;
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
	const endingSignals::held untilForgotten;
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
	removeAll();
	std::signal(signal, SIG_DFL);
	::raise(signal);
}

// The signals are caught for each file, as a copy of the server puts them back to ending it.
void temporaryFile::list() const {
	listed[ownPath] = ::getpid();
	endingSignals::catchWith(removeAllAndEnd);
}
