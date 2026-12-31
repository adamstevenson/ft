#pragma once
#include "json.h"
#include "openDescriptor.h"
#include "text.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A background program as its folder tells of it.
struct backgroundJob {
	// starting: its watcher has not written its pid yet.
	enum class phase { starting, running, ended, lost };

	struct ending {
		int exit = 0;
		int signal = 0;
		double at = 0;
	};

	std::string id;
	std::string folder;
	// The folder it runs in and belongs to.
	std::string workingFolder;
	// The command as a reader would type it.
	std::string display;
	double started = 0;
	long long pid = 0;
	// The start time that tells the job from another process given the same pid.
	long long startTicks = 0;
	std::optional<ending> end;
	phase state = phase::lost;

	// One that is starting is on its way to run, so it is not to be forgotten or replaced either.
	bool isRunning() const { return state == phase::running || state == phase::starting; }
	std::string log() const { return folder + "/output.log"; }
};

// The jobs on disk. Each is a folder under the state directory: job.json (what runs, where, since when), output.log
// (stdout and stderr), cursor (how far log has read) and two files that the job's watcher (jobWatcher.h) writes, so
// that they are there even when the server that started the job was killed: pid (the pid and its start time) and
// ended.json, once the program ends. A pid counts only with the start time it had, so a pid the kernel has since given
// to another process is never taken for the job. A job found gone without an ended.json gets a file named lost once its
// watcher has had time to write one, so it is waited for once and never again. While it runs there is also ending.room,
// which becomes ended.json.
//
// A job belongs to the directory it runs in. Its folder sits under one named for that directory, so two sessions in two
// directories can each run a job called web.
class jobStore {
public:
	// How long a job may take to have a pid; until then it is starting.
	static constexpr double START_SECONDS = 5;

	// Held while a job gets its folder or loses it. Of two servers that do so at once, both would find the same name
	// free, or one would delete the job that the other has just put in the place of an old one.
	class lock {
	public:
		lock();

	private:
		openDescriptor file;
	};

	// Where a job of this id in this directory is kept: the directory's name for a reader, a hash of its path so two
	// directories of one name stay apart.
	static std::string folderOf(const std::string& directory, const std::string& id);
	// Nothing when the folder holds no job.
	static std::optional<backgroundJob> load(const std::string& folder);
	// Every job, oldest first. The jobs found gone share one wait for their watchers.
	static std::vector<backgroundJob> all();
	// False when its folder could not be removed, the reason in files::lastProblem().
	static bool forget(const backgroundJob& job);
	// Makes a file of the size of an ending before the job starts, so that writeEnding() needs no more room on a disk that
	// the job has filled. When that fails, writeEnding() makes a file then.
	static void reserveEnding(const std::string& folder);
	// Keeps how a job ended. False when it was not written, the reason in files::lastProblem().
	static bool writeEnding(const std::string& folder, const backgroundJob::ending& ending);
	// Written whole and then renamed into place, so nobody reads a half-written file. False when it was not written.
	static bool writeWhole(const std::string& file, std::string_view content);
};
