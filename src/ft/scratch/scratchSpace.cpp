#include "scratchSpace.h"

#include "atomicFile.h"
#include "callSession.h"
#include "fail.h"
#include "fileAttributes.h"
#include "files.h"
#include "fileTree.h"
#include "hash.h"
#include "json.h"
#include "process.h"
#include "procTable.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <vector>

namespace {
	const std::string MANIFEST = ".ft-tmp-manifest.json";

	// A path ft tmp made and the session that made it; '' for one a manifest from before creators were kept lists,
	// which is no session's own.
	struct madePath {
		std::string path;
		std::string creator;
	};
	using madeList = std::vector<madePath>;

	// The session that makes a path: its top process with that process's start time, so a pid the kernel hands to a
	// later session is not taken for this one.
	std::string thisSession() {
		const long long root = callSession::rootPid();
		std::string started;
		if(const auto top = procTable::withoutCommand(root)) started = std::to_string(top->startTicks);
		return std::to_string(root) + ":" + started;
	}

	// A manifest that cannot be read is refused and stays as it is: a new one in its place would forget every path made
	// so far.
	madeList entriesIn(const std::string& manifest) {
		if(!files::exists(manifest)) return {};
		const std::optional<std::string> json = files::read(manifest);
		if(!json) fail("cannot read " + manifest + ", which lists what ft tmp made: " + files::lastProblem());
		if(json->empty()) return {};
		const Json::Parsed listed = Json::parse(*json);
		if(!listed.value.isList()) {
			fail(manifest + ", which lists what ft tmp made, holds no JSON list; move it away to start a new one");
		}
		madeList entries;
		for(const Json& item : listed.value.items()) {
			if(item.isText()) entries.push_back({item.text(), ""});
			if(item["path"].isText()) entries.push_back({item["path"].text(), item["creator"].text()});
		}
		return entries;
	}

	// Holds the manifest, made when it is not there, for as long as this lives.
	class manifestLock {
	public:
		explicit manifestLock(const std::string& path) : path(path) {
			lock();
			while(!isInPlace()) {
				::close(descriptor);
				lock();
			}
		}

		~manifestLock() { ::close(descriptor); }
		manifestLock(const manifestLock&) = delete;
		manifestLock& operator=(const manifestLock&) = delete;

	private:
		std::string path;
		int descriptor = -1;

		// Without the lock the call stops, which would leave the descriptor to nobody.
		void lock() {
			descriptor = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
			if(descriptor < 0) stop("open");
			int answer = ::flock(descriptor, LOCK_EX);
			while(answer != 0 && errno == EINTR) answer = ::flock(descriptor, LOCK_EX);
			if(answer == 0) return;
			const int reason = errno;
			::close(descriptor);
			errno = reason;
			stop("lock");
		}

		[[noreturn]] void stop(const std::string& doing) const {
			files::setSystemProblem();
			fail("cannot " + doing + " the ft tmp manifest in " + files::folderOf(path) + ": " + files::lastProblem());
		}

		// Whether the file locked is still the manifest: the call waited for may have put a new one in its place.
		bool isInPlace() const {
			struct stat locked {};
			const std::optional<struct stat> current = files::status(path);
			return ::fstat(descriptor, &locked) == 0 && current && current->st_ino == locked.st_ino
				&& current->st_dev == locked.st_dev;
		}
	};

	// The manifest, locked for as long as this lives: two ft tmp calls at once each read and replace it.
	class lockedManifest {
	public:
		explicit lockedManifest(const std::string& path) : path(path), lock(path) { entries = entriesIn(path); }

		// Lists a path made just now. One that cannot be listed goes again, since no later call would find it.
		void add(const std::string& made) {
			entries.push_back({made, thisSession()});
			const std::optional<ftError> error = failureOf([this]() { save(); });
			if(!error) return;
			fileTree::removeTree(made);
			fail(error->message, error->exitCode);
		}

		void save() const {
			Json listed = Json::list();
			for(const auto& [made, creator] : entries) {
				listed.push(Json::object({{"path", made}, {"creator", creator}}));
			}
			Json::Style style;
			style.bareSlashes = true;
			style.replacesInvalid = true;
			atomicFile::write(path, listed.encoded(style).value_or(""), 0600);
		}

		madeList entries;

	private:
		std::string path;
		manifestLock lock;
	};
}

scratchSpace scratchSpace::forThisJob() {
	const std::string job = process::environmentValue("CLAUDE_JOB_DIR");
	if(!job.empty()) return scratchSpace(text::trimRight(job, "/") + "/tmp");
	const std::string user = fileAttributes::userName(::geteuid());
	return scratchSpace(text::trimRight(files::temporaryFolder(), "/") + "/ft-" + user);
}

std::string scratchSpace::makeFile(const std::string& ending) const {
	const std::string path = freshPath(ending);
	lockedManifest manifest(manifestPath());
	const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
	if(descriptor < 0) {
		files::setSystemProblem();
		fail("cannot create " + path + ": " + files::lastProblem());
	}
	::close(descriptor);
	manifest.add(path);
	return path;
}

std::string scratchSpace::makeFolder(const std::string& ending) const {
	const std::string path = freshPath(ending);
	lockedManifest manifest(manifestPath());
	if(!files::makeFolder(path, 0700)) fail("cannot create " + path + ": " + files::lastProblem());
	manifest.add(path);
	return path;
}

orderedMap<std::string, bool> scratchSpace::madePaths() const {
	orderedMap<std::string, bool> made;
	const std::string mine = thisSession();
	for(const madePath& entry : entriesIn(manifestPath())) {
		if(owns(entry.path) && fileTree::occupied(entry.path)) made[entry.path] = entry.creator == mine;
	}
	return made;
}

scratchSpace::cleaning scratchSpace::clean() const {
	cleaning outcome;
	if(!files::isFolder(folder)) return outcome;
	prepareRoot();
	lockedManifest manifest(manifestPath());
	const std::string mine = thisSession();
	madeList kept;
	for(const madePath& entry : manifest.entries) {
		if(!fileTree::occupied(entry.path)) {
			outcome.gone++;
			continue;
		}
		if(!owns(entry.path)) {
			kept.push_back(entry);
			continue;
		}
		if(entry.creator != mine) {
			outcome.others.push_back(entry.path);
			kept.push_back(entry);
			continue;
		}
		const std::string problem = fileTree::removeTree(entry.path);
		if(problem.empty()) {
			outcome.removed.push_back(entry.path);
			continue;
		}
		outcome.failed.push_back(entry.path + ": " + problem);
		kept.push_back(entry);
	}
	manifest.entries = kept;
	manifest.save();
	return outcome;
}

long long scratchSpace::entryCount() const {
	if(!files::isFolder(folder)) return 0;
	const Strings entries = fileTree::entries(folder);
	return static_cast<long long>(entries.size()) - std::count(entries.begin(), entries.end(), MANIFEST);
}

std::string scratchSpace::freshPath(const std::string& ending) const {
	prepareRoot();
	const std::string path = folder + "/" + hash::randomHex(4);
	if(ending.empty()) return path;
	return path + "-" + ending;
}

// The root is private to this user. One that exists already has to be a real folder this user owns, since in a
// shared temp dir anyone can create the name first.
void scratchSpace::prepareRoot() const {
	if(!fileTree::occupied(folder) && !files::makeFolder(folder, 0700, true)) {
		fail("cannot create " + folder + ": " + files::lastProblem());
	}
	const std::optional<struct stat> status = files::linkStatus(folder);
	const bool isOwn = status && S_ISDIR(status->st_mode) && status->st_uid == ::geteuid();
	if(!isOwn) fail(folder + " is not a folder this user owns, so ft tmp will not use it");
}

std::string scratchSpace::manifestPath() const {
	return folder + "/" + MANIFEST;
}

bool scratchSpace::owns(const std::string& path) const {
	if(files::nameOf(path) == MANIFEST) return false;
	const std::optional<std::string> place = files::resolved(files::folderOf(path));
	return place && place == files::resolved(folder);
}
