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
	// How long a watcher tries to record an ending, and the pause between two tries.
	constexpr double RECORD_SECONDS = 10;
	constexpr double RETRY_SECONDS = 0.1;
	const std::string LOG = "/output.log";
	const std::string NO_WATCHER = "ft_job: could not start the watcher";

	int openLog(const std::string& folder) {
		return ::open((folder + LOG).c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
	}

	// Starts the work with no input and its output going to the job's log. Below 0 when it cannot, the reason in
	// files::lastProblem().
	pid_t startLogged(const std::string& folder, const std::function<int()>& work) {
		const openDescriptor none(::open("/dev/null", O_RDONLY | O_CLOEXEC));
		if(none.get() < 0) {
			files::setSystemProblem();
			return -1;
		}
		const openDescriptor log(openLog(folder));
		if(log.get() < 0) {
			files::setSystemProblem();
			return -1;
		}
		return process::start({none.get(), log.get(), log.get()}, work);
	}

	// The exit code for a program that errno says could not be started.
	int exitOfProblem() {
		if(errno == ENOENT) return exitStatus::NOT_FOUND;
		return exitStatus::NOT_STARTED;
	}

	// Says in the job's log why its watcher did not start; the exit code.
	int notWatched(const std::string& reason) {
		console::err(NO_WATCHER + ": " + reason + "\n");
		return exitStatus::NOT_STARTED;
	}

	// Starts the watcher in a process that nobody waits for. 0 once it runs, else an exit code, the reason in the log.
	int startWatcher(const std::string& folder) {
		int ends[2];
		if(::pipe(ends) != 0) {
			files::setSystemProblem();
			return notWatched(files::lastProblem());
		}
		const openDescriptor heard(ends[0]);
		openDescriptor told(ends[1]);
		// The watcher's program closes them as it starts, so an end without a word is success.
		process::keepToSelf(heard.get());
		process::keepToSelf(told.get());
		const pid_t watcher = ::fork();
		if(watcher < 0) {
			files::setSystemProblem();
			return notWatched(files::lastProblem());
		}
		if(watcher == 0) {
			process::become(process::ownPath(), {jobWatcher::ARGUMENT, folder});
			const char exit = static_cast<char>(exitOfProblem());
			notWatched("cannot run " + process::ownPath() + ": " + files::lastProblem());
			if(::write(told.get(), &exit, 1) != 1) return FT_ERROR;
			return exit;
		}
		told.close();
		char exit = 0;
		while(::read(heard.get(), &exit, 1) < 0 && errno == EINTR) {}
		return exit;
	}

	// The last line of the job's log, which holds nothing yet but why the watcher did not start.
	std::string reasonInLog(const std::string& folder) {
		const std::string log = text::trimRight(files::read(folder + LOG).value_or(""));
		if(log.empty()) return NO_WATCHER + "; " + folder + LOG + " does not say why";
		return log.substr(log.rfind('\n') + 1);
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
		const int exit = exitOfProblem();
		return notStarted(job, files::lastProblem(), exit);
	}

	// The pid with the start time that later tells it from another process given the same pid. A child that has ended
	// keeps both until it is waited for.
	std::string identityOf(pid_t child) {
		const runningProcess started = procTable::withoutCommand(child).value_or(runningProcess());
		return std::to_string(child) + " " + std::to_string(started.startTicks);
	}

	// A write that fails is said in the job's log, the one place a watcher is heard.
	void sayUnwritten(const std::string& file) {
		console::err("ft_job: cannot write " + file + ": " + files::lastProblem() + "\n");
	}

	// Whether another folder has the name of the one opened: a job found gone may be forgotten and its name given to a new
	// one while its watcher still tries to record how it ended.
	bool isReplaced(const openDescriptor& opened, const std::string& folder) {
		struct stat own = {};
		const std::optional<struct stat> named = files::status(folder);
		if(!named || ::fstat(opened.get(), &own) != 0) return false;
		return named->st_dev != own.st_dev || named->st_ino != own.st_ino;
	}

	// Tried for some seconds, as nobody else can tell how the job ended.
	bool recordEnding(const openDescriptor& opened, const std::string& folder, const process::ending& ended) {
		const backgroundJob::ending ending = {ended.exit, ended.signal, wallClock::preciseNow()};
		while(!isReplaced(opened, folder)) {
			if(jobStore::writeEnding(folder, ending)) return true;
			if(wallClock::preciseNow() >= ending.at + RECORD_SECONDS) {
				sayUnwritten(folder + "/ended.json");
				return false;
			}
			wallClock::sleep(RETRY_SECONDS);
		}
		return false;
	}
}

// The watcher is started by a process that ends at once, so the job is no child of this server and outlives it.
void jobWatcher::launch(const std::string& folder) {
	const pid_t starter = startLogged(folder, [&]() {
		::setsid();
		return startWatcher(folder);
	});
	process::ending ending = {exitStatus::NOT_STARTED, 0};
	std::string reason = NO_WATCHER + ": " + files::lastProblem();
	if(starter >= 0) {
		ending = process::endOf(starter);
		// Below 0 the system does not say, and the watcher may well run.
		if(ending.exit <= 0) return;
		reason = reasonInLog(folder);
	}
	// Without an ending the job would count as one that is starting, and hold its name.
	if(!jobStore::writeEnding(folder, {ending.exit, ending.signal, wallClock::preciseNow()})) {
		reason += "; nor could that be recorded: " + files::lastProblem();
	}
	fail(reason);
}

int jobWatcher::watch(const std::string& folder) {
	const openDescriptor opened(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
	const Json job = Json::parse(files::read(folder + "/job.json").value_or("")).value;
	if(opened.get() < 0 || !job.isObject()) {
		console::err("ft_job: cannot read the job in " + folder + "\n");
		return FT_ERROR;
	}
	jobStore::reserveEnding(folder);
	const pid_t child = startLogged(folder, [&]() { return becomeJob(job); });
	if(child < 0) {
		console::err("ft_job: could not start " + job["display"].text() + ": " + files::lastProblem() + "\n");
		recordEnding(opened, folder, {exitStatus::NOT_STARTED, 0});
		return FT_ERROR;
	}
	const bool isPidWritten = jobStore::writeWhole(folder + "/pid", identityOf(child));
	if(!isPidWritten) {
		sayUnwritten(folder + "/pid");
		console::err("ft_job: ended " + job["display"].text() + ", as no call could stop it without its pid\n");
		procTable::stopTree(child);
	}
	const bool isEndWritten = recordEnding(opened, folder, process::endOf(child));
	if(isPidWritten && isEndWritten) return FT_OK;
	return FT_ERROR;
}
