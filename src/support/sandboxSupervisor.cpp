#include "endingSignals.h"
#include "fail.h"
#include "files.h"
#include "ownTree.h"
#include "process.h"
#include "sandbox.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

namespace {
	const std::string FOLDER_PREFIX = "ft-sandbox-";
	// A folder this young may belong to a supervisor that has not locked it yet.
	constexpr long long SETTLED_SECONDS = 60;
	// How long the copy may take to end once it is asked to, and then what it left.
	constexpr unsigned GRACE_SECONDS = 5;
	constexpr int LOOK_MILLISECONDS = 1;

	// The copy a signal is handed on to, 0 before there is one, and the signal that came before it.
	volatile std::sig_atomic_t supervised = 0;
	volatile std::sig_atomic_t earlySignal = 0;

	void killSupervised(int) {
		if(supervised != 0) ::kill(static_cast<pid_t>(supervised), SIGKILL);
	}

	void handOn(int signal) {
		const int problem = errno;
		if(supervised == 0) {
			earlySignal = signal;
		} else {
			::kill(static_cast<pid_t>(supervised), signal);
			::alarm(GRACE_SECONDS);
		}
		errno = problem;
	}

	// The temporary folder of one sandbox. It is locked for as long as its supervisor lives, so the next one can tell
	// the folders of those that were killed.
	class privateFolder {
	public:
		privateFolder() {
			const std::string parent = files::temporaryFolder();
			std::string path = parent + "/" + namesOf(::getpid()) + "XXXXXX";
			if(::mkdtemp(path.data()) == nullptr) {
				files::setSystemProblem();
				fail("the sandbox cannot make a temporary folder in " + parent + ": " + files::lastProblem());
			}
			ownPath = files::resolved(path).value_or(path);
			lock = lockOf(ownPath);
		}

		~privateFolder() {
			if(!ownTree::remove(ownPath)) console::err("the temporary folder " + ownPath + " could not be removed whole\n");
			if(lock >= 0) ::close(lock);
		}

		privateFolder(const privateFolder&) = delete;
		privateFolder& operator=(const privateFolder&) = delete;

		const std::string& path() const { return ownPath; }

		static void removeThatOf(pid_t supervisor) {
			const std::string names = files::temporaryFolder() + "/" + namesOf(supervisor) + "*";
			for(const std::string& folder : files::matching(names)) {
				if(isOwn(folder)) ownTree::remove(folder);
			}
		}

		static void removeAbandoned() {
			const std::string parent = files::temporaryFolder();
			for(const std::string& name : files::names(parent).value_or(Strings{})) {
				const std::string folder = parent + "/" + name;
				if(!text::startsWith(name, FOLDER_PREFIX) || !isSettledAndOwn(folder)) continue;
				const int free = lockOf(folder);
				if(free < 0) continue;
				ownTree::remove(folder);
				::close(free);
			}
		}

	private:
		std::string ownPath;
		int lock = -1;

		static std::string namesOf(pid_t supervisor) { return FOLDER_PREFIX + std::to_string(supervisor) + "-"; }

		// An open lock on the folder, or -1 when another process holds it.
		static int lockOf(const std::string& folder) {
			const int descriptor = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
			if(descriptor < 0 || ::flock(descriptor, LOCK_EX | LOCK_NB) == 0) return descriptor;
			::close(descriptor);
			return -1;
		}

		static bool isOwn(const std::string& folder) {
			const std::optional<struct stat> found = files::linkStatus(folder);
			return found && S_ISDIR(found->st_mode) && found->st_uid == ::geteuid();
		}

		static bool isSettledAndOwn(const std::string& folder) {
			const std::optional<struct stat> found = files::linkStatus(folder);
			return found && isOwn(folder) && found->st_mtime < ::time(nullptr) - SETTLED_SECONDS;
		}
	};

	// What the copy leaves behind becomes a child of this process and not of the system's first one.
	void adoptOrphans() {
#ifdef __linux__
		::prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0);
#endif
	}

	// A process that is killed with its parent would leave the programs and the folder behind, so it is asked to end
	// instead. Where SIGTERM is ignored it stays as it was, or this process would outlive its parent.
	void endInOrderWithParent() {
#ifdef __linux__
		int atItsEnd = 0;
		if(::prctl(PR_GET_PDEATHSIG, &atItsEnd) != 0 || atItsEnd == 0) return;
		struct sigaction current = {};
		if(::sigaction(SIGTERM, nullptr, &current) != 0 || current.sa_handler != handOn) return;
		if(::prctl(PR_SET_PDEATHSIG, SIGTERM) == 0) return;
		files::setSystemProblem();
		fail("the sandbox cannot be ended with the process that started it: " + files::lastProblem());
#endif
	}

	// The copy has the signals back as they were, and one that came before that is not lost.
	void takeSignalsBack() {
		endingSignals::release();
		std::signal(SIGALRM, SIG_DFL);
		if(earlySignal != 0) ::raise(earlySignal);
	}

	// Waits for the copy. What ends before it was left by a program inside, and is collected at once as it would be
	// outside, where a program that stops another by its pid can wait for the pid to go.
	process::ending endOfCopy(pid_t copy) {
		int status = 0;
		pid_t ended = 0;
		while(ended != copy) {
			ended = ::waitpid(-1, &status, 0);
			if(ended < 0 && errno != EINTR) return {};
		}
		return process::endingOf(status);
	}

	// The pids of the children, or nothing on a kernel that does not list them.
	std::optional<Strings> listedChildren() {
		const std::string thread = std::to_string(::getpid());
		const std::optional<std::string> listed = files::read("/proc/self/task/" + thread + "/children");
		if(!listed) return std::nullopt;
		return text::split(" ", text::trim(*listed));
	}

	// The same from the entries of all processes, which takes longer.
	Strings childrenAmongAll() {
		const pid_t parent = ::getpid();
		Strings children;
		for(const std::string& name : files::names("/proc").value_or(Strings{})) {
			if(text::toInteger(name) <= 0) continue;
			const std::string stat = files::read("/proc/" + name + "/stat").value_or("");
			// "pid (name) state parent", where the name may hold anything.
			const std::size_t end = stat.rfind(") ");
			if(end == std::string::npos) continue;
			const Strings words = text::split(" ", stat.substr(end));
			if(words.size() > 2 && text::toInteger(words[2]) == parent) children.push_back(name);
		}
		return children;
	}

	void killChildren() {
		std::optional<Strings> children = listedChildren();
		if(!children) children = childrenAmongAll();
		for(const std::string& child : *children) {
			const pid_t pid = static_cast<pid_t>(text::toInteger(child));
			// 0 would be this process and its whole group.
			if(pid > 1) ::kill(pid, SIGKILL);
		}
	}

	// Collects every child that has ended, and says whether one is left.
	bool hasChildLeft() {
		pid_t ended = 0;
		do {
			ended = ::waitpid(-1, nullptr, WNOHANG);
		} while(ended > 0 || (ended < 0 && errno == EINTR));
		return ended == 0;
	}

	// The children of a process that dies come here in their turn, so this goes on until there is none. A program that
	// hands itself on by fork has a new pid each time, and only a look and a kill that are close together catch it.
	void endWhatIsLeft() {
		const auto latest = std::chrono::steady_clock::now() + std::chrono::seconds(GRACE_SECONDS);
		while(hasChildLeft()) {
			if(std::chrono::steady_clock::now() > latest) {
				console::err("a program in the sandbox could not be ended, and goes on in it\n");
				return;
			}
			killChildren();
			::poll(nullptr, 0, LOOK_MILLISECONDS);
		}
	}
}

void sandbox::removeFolderOf(pid_t supervisor) {
	privateFolder::removeThatOf(supervisor);
}

int sandbox::supervise(const std::function<int(const std::string& temporaryFolder)>& work) {
	privateFolder::removeAbandoned();
	adoptOrphans();
	// Before the folder is made, or a signal in between would leave it behind.
	std::signal(SIGALRM, killSupervised);
	endingSignals::catchWith(handOn);
	endInOrderWithParent();
	const privateFolder temporary;
	const pid_t supervisor = ::getpid();
	const pid_t copy = process::start({STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}, [&]() {
		process::endWithParent(supervisor);
		takeSignalsBack();
		return work(temporary.path());
	});
	if(copy < 0) fail("the sandbox cannot start a process: " + files::lastProblem());
	supervised = copy;
	if(earlySignal != 0) handOn(earlySignal);
	const process::ending ending = endOfCopy(copy);
	supervised = 0;
	::alarm(0);
	endWhatIsLeft();
	return ending.exit;
}
