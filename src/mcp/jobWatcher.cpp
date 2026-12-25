#include "jobWatcher.h"

#include "exitStatus.h"
#include "fail.h"
#include "files.h"
#include "jobStore.h"
#include "openDescriptor.h"
#include "process.h"
#include "procTable.h"
#include "wallClock.h"

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace {
	int openLog(const std::string& folder) {
		return ::open((folder + "/output.log").c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
	}

	// Starts the work with no input and its output going to the job's log.
	pid_t startLogged(const std::string& folder, const std::function<int()>& work) {
		const openDescriptor none(::open("/dev/null", O_RDONLY | O_CLOEXEC));
		const openDescriptor log(openLog(folder));
		if(none.get() < 0 || log.get() < 0) return -1;
		return process::start({none.get(), log.get(), log.get()}, work);
	}

	// Says in the job's log why it did not start; the exit code.
	int notStarted(const Json& job, const std::string& reason, int exit) {
		console::out("ft_job: could not start " + job["display"].text() + ": " + reason + "\n");
		return exit;
	}

	int becomeJob(const Json& job) {
		Strings command = job["argv"].texts();
		if(command.empty()) return notStarted(job, "it names no program", exitStatus::NOT_FOUND);
		const std::string folder = job["cwd"].text();
		if(::chdir(folder.c_str()) != 0) {
			files::setSystemProblem();
			return notStarted(job, "cannot enter " + folder + ": " + files::lastProblem(), exitStatus::NOT_STARTED);
		}
		const std::string program = command[0];
		command.erase(command.begin());
		process::become(program, command);
		int exit = exitStatus::NOT_STARTED;
		if(errno == ENOENT) exit = exitStatus::NOT_FOUND;
		return notStarted(job, files::lastProblem(), exit);
	}

	// The pid with the start time that later tells it from another process given the same pid. A child that has ended
	// keeps both until it is waited for.
	std::string identityOf(pid_t child) {
		const runningProcess started = procTable::withoutCommand(child).value_or(runningProcess());
		return std::to_string(child) + " " + std::to_string(started.startTicks);
	}

	// A write that fails is said in the job's log, the one place a watcher is heard.
	bool record(const std::string& file, const std::string& content) {
		if(jobStore::writeWhole(file, content)) return true;
		console::err("ft_job: cannot write " + file + ": " + files::lastProblem() + "\n");
		return false;
	}
}

// The watcher is started by a process that ends at once, so the job is no child of this server and outlives it.
void jobWatcher::launch(const std::string& folder) {
	const pid_t starter = startLogged(folder, [&]() {
		::setsid();
		if(::fork() != 0) return 0;
		process::become(process::ownPath(), {ARGUMENT, folder});
		return exitStatus::NOT_FOUND;
	});
	if(starter < 0) fail("ft_job: could not start the watcher");
	process::endOf(starter);
}

int jobWatcher::watch(const std::string& folder) {
	const Json job = Json::parse(files::read(folder + "/job.json").value_or("")).value;
	if(!job.isObject()) return FT_ERROR;
	const pid_t child = startLogged(folder, [&]() { return becomeJob(job); });
	if(child < 0) return FT_ERROR;
	const bool isPidWritten = record(folder + "/pid", identityOf(child));
	const process::ending ending = process::endOf(child);
	const Json ended = Json::object({{"exit", ending.exit}, {"signal", ending.signal},
		{"ended", wallClock::preciseNow()}});
	const bool isEndWritten = record(folder + "/ended.json", ended.plain());
	if(isPidWritten && isEndWritten) return FT_OK;
	return FT_ERROR;
}
