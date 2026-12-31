#include "jobStore.h"

#include "fail.h"
#include "files.h"
#include "hash.h"
#include "procTable.h"
#include "regex.h"
#include "stateFolder.h"
#include "wallClock.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace {
	// A job found gone with no record of its ending gets this long for its watcher to write one.
	constexpr double ENDING_GRACE = 0.3;
	const std::string LOST = "/lost";
	const std::string RECORD = "/job.json";
	const std::string ENDED = "/ended.json";
	const std::string ENDING_ROOM = "/ending.room";
	// More than an ending takes; the rest stays spaces.
	constexpr std::size_t ENDING_BYTES = 512;
	// What a folder's name may still hold beside "-" and 12 digits of a hash: the system takes 255 bytes.
	constexpr std::size_t LONGEST_READABLE_NAME = 242;

	std::string jobsFolder() {
		return stateFolder::of("jobs");
	}

	int openedLock() {
		const std::string path = jobsFolder() + "/lock";
		if(!files::makeFolder(jobsFolder(), 0700, true)) {
			fail("ft_job: cannot make " + jobsFolder() + ": " + files::lastProblem());
		}
		const int descriptor = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
		if(descriptor >= 0) return descriptor;
		files::setSystemProblem();
		fail("ft_job: cannot open " + path + ": " + files::lastProblem());
	}

	Json contentOf(const std::string& file) {
		return Json::parse(files::read(file).value_or("")).value;
	}

	// Writes over the start of a file and leaves its size, so a full disk is no obstacle.
	bool writeOver(const std::string& file, const std::string& content) {
		const int descriptor = ::open(file.c_str(), O_WRONLY | O_CLOEXEC);
		if(descriptor < 0) return false;
		const bool isWhole = ::write(descriptor, content.data(), content.size()) == static_cast<ssize_t>(content.size());
		return ::close(descriptor) == 0 && isWhole;
	}

	void readPid(backgroundJob& job) {
		const Strings written = text::split(" ", files::read(job.folder + "/pid").value_or(""));
		if(written.size() != 2) return;
		job.pid = text::toInteger(written[0]);
		job.startTicks = text::toInteger(written[1]);
	}

	void readState(backgroundJob& job) {
		if(job.pid == 0) readPid(job);
		const Json ending = contentOf(job.folder + ENDED);
		if(ending.size() > 0) {
			job.end = {static_cast<int>(ending["exit"].integer()), static_cast<int>(ending["signal"].integer()),
				ending["ended"].real()};
			job.state = backgroundJob::phase::ended;
			return;
		}
		if(job.pid == 0) {
			const bool isNew = wallClock::preciseNow() - job.started < jobStore::START_SECONDS;
			if(isNew) job.state = backgroundJob::phase::starting;
			return;
		}
		runningProcess started;
		started.pid = job.pid;
		started.startTicks = job.startTicks;
		if(procTable::stillRuns(started)) job.state = backgroundJob::phase::running;
	}

	std::optional<backgroundJob> readJob(const std::string& folder) {
		const Json stored = contentOf(folder + RECORD);
		if(!stored.isObject()) return std::nullopt;
		backgroundJob job;
		job.id = files::nameOf(folder);
		job.folder = folder;
		job.workingFolder = stored["cwd"].text();
		job.display = stored["display"].text();
		job.started = stored["started"].real();
		// Only a job that an earlier version started has its pid here.
		job.pid = stored["pid"].integer();
		job.startTicks = stored["startTicks"].integer();
		readState(job);
		return job;
	}

	// Listed and not matched by a glob, which passes over a leading dot and reads the characters of the path itself.
	Strings namesIn(const std::string& folder) {
		return files::names(folder).value_or(Strings());
	}

	bool awaitsEnding(const backgroundJob& job) {
		return job.state == backgroundJob::phase::lost && !files::exists(job.folder + LOST);
	}

	void awaitEndings(std::vector<backgroundJob>& jobs) {
		std::vector<backgroundJob*> awaited;
		for(backgroundJob& job : jobs) {
			if(awaitsEnding(job)) awaited.push_back(&job);
		}
		if(awaited.empty()) return;
		wallClock::sleep(ENDING_GRACE);
		for(backgroundJob* job : awaited) {
			readState(*job);
			// A mark that cannot be made only costs the next call the same wait.
			if(job->state == backgroundJob::phase::lost) files::write(job->folder + LOST, "");
		}
	}
}

// A file system that knows no locks leaves the servers unguarded against each other, which is no reason to run no job.
jobStore::lock::lock() : file(openedLock()) {
	while(::flock(file.get(), LOCK_EX) != 0 && errno == EINTR) {}
}

std::string jobStore::folderOf(const std::string& directory, const std::string& id) {
	const std::string name = regex::replace("~[^\\w.-]~", "_", files::nameOf(directory));
	return jobsFolder() + "/" + name.substr(0, LONGEST_READABLE_NAME) + "-" + hash::ofText(directory, "sha1").substr(0, 12) + "/" + id;
}

std::optional<backgroundJob> jobStore::load(const std::string& folder) {
	const std::optional<backgroundJob> found = readJob(folder);
	if(!found) return std::nullopt;
	std::vector<backgroundJob> jobs = {*found};
	awaitEndings(jobs);
	return jobs[0];
}

std::vector<backgroundJob> jobStore::all() {
	std::vector<backgroundJob> jobs;
	for(const std::string& directory : namesIn(jobsFolder())) {
		const std::string folder = jobsFolder() + "/" + directory;
		for(const std::string& id : namesIn(folder)) {
			const std::optional<backgroundJob> job = readJob(folder + "/" + id);
			if(job) jobs.push_back(*job);
		}
	}
	awaitEndings(jobs);
	std::ranges::stable_sort(jobs, {}, &backgroundJob::started);
	return jobs;
}

// job.json goes last, so that a job that could not be removed whole is still listed and can be forgotten again.
bool jobStore::forget(const backgroundJob& job) {
	// Another call may have forgotten it since.
	if(!files::exists(job.folder)) return true;
	const std::optional<Strings> names = files::names(job.folder);
	if(!names) return false;
	const std::string record = job.folder + RECORD;
	for(const std::string& name : *names) {
		const std::string file = job.folder + "/" + name;
		if(file != record && !files::removeFile(file)) return false;
	}
	if(!files::removeFile(record) || !files::removeFolder(job.folder)) return false;
	// The folder of a directory's jobs goes with the last of them, and stays while there are others.
	files::removeFolder(files::folderOf(job.folder));
	return true;
}

void jobStore::reserveEnding(const std::string& folder) {
	files::write(folder + ENDING_ROOM, std::string(ENDING_BYTES, ' '));
}

bool jobStore::writeEnding(const std::string& folder, const backgroundJob::ending& ending) {
	const std::string content = Json::object({{"exit", ending.exit}, {"signal", ending.signal},
		{"ended", ending.at}}).plain();
	const std::string room = folder + ENDING_ROOM;
	if(writeOver(room, content) && files::rename(room, folder + ENDED)) return true;
	return writeWhole(folder + ENDED, content);
}

bool jobStore::writeWhole(const std::string& file, std::string_view content) {
	return files::write(file + ".tmp", content) && files::rename(file + ".tmp", file);
}
