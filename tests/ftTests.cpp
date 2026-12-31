// Runs the tests, each in a process of its own and as many at a time as there are processors:
//   ft-tests [--bin=<folder>] [--jobs=<n>] [--times] [--list] [suite | suite/part of a test's name]...
// --bin names the folder of the programs under test (default: the one this program is in), --times also prints the
// slowest tests, and --list only names them.
#include "endingSignals.h"
#include "fail.h"
#include "files.h"
#include "process.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <algorithm>
#include <csignal>
#include <map>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
	constexpr double LONGEST_TEST_SECONDS = 300;
	constexpr double LOOK_SECONDS = 0.002;
	constexpr std::size_t SLOWEST_SHOWN = 15;
	// The answers hold dates in the zone the tests work them out in.
	constexpr const char* ZONE = "US/Eastern";
	constexpr const char* MACHINE_ZONE = "UTC";

	// The signal that asks this program to end, 0 for none so far.
	volatile std::sig_atomic_t interruption = 0;

	void interrupt(int signal) {
		interruption = signal;
	}

	struct runnerOptions {
		std::string programs;
		std::size_t jobs = 1;
		bool showsTimes = false;
		bool onlyLists = false;
		Strings chosen;
	};

	struct suiteTally {
		std::size_t left = 0;
		long long passed = 0;
		long long failed = 0;
		std::string failures;
	};

	struct finishedTest {
		std::string name;
		double seconds;
	};

	[[noreturn]] void refuse(const std::string& reason) {
		console::err(reason + "\n");
		console::flush();
		::_exit(1);
	}

	// The tests run programs they write there, and name them in LD_PRELOAD and in lines for a shell, where a space ends
	// a path. Hundreds of them would fail without a word of the cause.
	void requireUsableFolder() {
		const std::string folder = files::temporaryFolder();
		const std::string advice = "; TMPDIR=<folder> names another for the tests";
		if(text::contains(folder, " ")) refuse("the folder " + folder + " has a space in its path" + advice);
		const std::string script = files::newTemporary(folder, "ft-tests-");
		const bool isWritten = !script.empty() && files::write(script, "#!/bin/sh\n") && files::setMode(script, 0700);
		const std::string problem = files::lastProblem();
		const bool isRun = isWritten && process::run({.command = {script}}).exit == 0;
		if(!script.empty()) files::removeFile(script);
		if(!isWritten) refuse("cannot write in " + folder + ": " + problem + advice);
		if(!isRun) refuse("no program can be run from " + folder + ", which may be mounted noexec" + advice);
	}

	std::string nameOf(const testGroup::member& member) {
		return member.suite + "/" + member.test.name;
	}

	runnerOptions optionsFrom(const Strings& arguments) {
		runnerOptions options;
		options.programs = files::folderOf(process::ownPath());
		options.jobs = static_cast<std::size_t>(std::max(1L, ::sysconf(_SC_NPROCESSORS_ONLN)));
		for(const std::string& argument : arguments) {
			const std::string value = argument.substr(std::min(argument.size(), argument.find('=') + 1));
			if(text::startsWith(argument, "--bin=")) {
				options.programs = files::resolved(value).value_or(value);
			} else if(text::startsWith(argument, "--jobs=")) {
				options.jobs = static_cast<std::size_t>(std::max(1LL, text::toInteger(value)));
			} else if(argument == "--times") {
				options.showsTimes = true;
			} else if(argument == "--list") {
				options.onlyLists = true;
			} else if(text::startsWith(argument, "--")) {
				refuse("no option " + argument + "; there are --bin=, --jobs=, --times and --list");
			} else {
				options.chosen.push_back(argument);
			}
		}
		if(!files::isFile(options.programs + "/ft")) refuse("no ft in " + options.programs + "; make builds it in build");
		return options;
	}

	bool isChosenBy(const testGroup::member& member, const std::string& choice) {
		if(!text::contains(choice, "/")) return member.suite == choice;
		const Strings parts = text::split("/", choice, 2);
		return member.suite == parts[0] && text::contains(member.test.name, parts[1]);
	}

	std::vector<testGroup::member> chosenTests(const Strings& choices) {
		if(choices.empty()) return testGroup::all();
		std::vector<testGroup::member> chosen;
		for(const std::string& choice : choices) {
			const std::size_t before = chosen.size();
			for(const testGroup::member& member : testGroup::all()) {
				if(isChosenBy(member, choice)) chosen.push_back(member);
			}
			if(chosen.size() == before) refuse("no test " + choice + "; --list names them all");
		}
		return chosen;
	}

	// The whole life of a test's process.
	[[noreturn]] void live(const testGroup::member& member, const std::string& root) {
		::prctl(PR_SET_PDEATHSIG, SIGKILL);
		// The session of whoever runs the tests is none of their business: ft would take its leader, which may be a
		// process above a sandbox, for the top of the test's session. The test leads its process group as well.
		const bool leadsSession = ::setsid() >= 0;
		// Whoever runs the tests may ignore them, as a script does for what it starts with &.
		for(const int signal : {SIGTERM, SIGINT, SIGHUP, SIGQUIT}) std::signal(signal, SIG_DFL);
		std::signal(SIGPIPE, SIG_IGN);
		testCase test(root, root + "/results");
		if(!leadsSession) test.stop("cannot start a session of its own");
		const std::optional<ftError> error = failureOf([&]() { member.test.work(test); });
		if(error) test.stop(error->message);
		test.reportPassed();
		::_exit(0);
	}

	class testRunner {
	public:
		explicit testRunner(const runnerOptions& options) : options(options) {}

		// Whether every check held.
		bool run(const std::vector<testGroup::member>& tests) {
			std::vector<testGroup::member> alone;
			std::vector<testGroup::member> together;
			for(const testGroup::member& member : tests) {
				tallies[member.suite].left++;
				if(member.test.beside == company::none) {
					alone.push_back(member);
				} else {
					together.push_back(member);
				}
			}
			runAll(together, options.jobs);
			runAll(alone, 1);
			if(options.showsTimes) showSlowest();
			return showTotal();
		}

	private:
		struct runningTest {
			testGroup::member member;
			std::string root;
			double started;
			bool isOverdue = false;
		};

		const runnerOptions& options;
		std::map<std::string, suiteTally> tallies;
		std::map<pid_t, runningTest> running;
		std::vector<finishedTest> finished;

		void runAll(const std::vector<testGroup::member>& tests, std::size_t most) {
			std::size_t next = 0;
			while(next < tests.size() || !running.empty()) {
				while(next < tests.size() && running.size() < most) start(tests[next++]);
				if(!takeEnded()) wallClock::sleep(LOOK_SECONDS);
				stopOverdue();
				if(interruption != 0) endInterrupted();
			}
		}

		// The folders of the tests that run go with them.
		[[noreturn]] void endInterrupted() {
			for(const auto& [child, test] : running) kill(child);
			for(const auto& [child, test] : running) {
				process::endOf(child);
				removeFolder(test.root);
			}
			endingSignals::release();
			::raise(interruption);
			::_exit(1);
		}

		void start(const testGroup::member& member) {
			std::string pattern = files::temporaryFolder() + "/ft-test-XXXXXX";
			if(::mkdtemp(pattern.data()) == nullptr) refuse("cannot make a folder in " + files::temporaryFolder());
			const std::string root = files::resolved(pattern).value_or(pattern);
			console::flush();
			const pid_t child = ::fork();
			if(child < 0) refuse("cannot start another process");
			if(child == 0) {
				::freopen("/dev/null", "r", stdin);
				::freopen("/dev/null", "w", stdout);
				::freopen("/dev/null", "w", stderr);
				live(member, root);
			}
			running.emplace(child, runningTest{member, root, wallClock::preciseNow()});
		}

		bool takeEnded() {
			int status = 0;
			const pid_t child = ::waitpid(-1, &status, WNOHANG);
			if(child <= 0) return false;
			const auto found = running.find(child);
			if(found == running.end()) return true;
			// What the test left running in its group.
			::kill(-child, SIGKILL);
			const runningTest test = found->second;
			running.erase(found);
			finished.push_back({nameOf(test.member), wallClock::preciseNow() - test.started});
			count(test, status);
			removeFolder(test.root);
			return true;
		}

		void stopOverdue() {
			const double now = wallClock::preciseNow();
			for(auto& [child, test] : running) {
				if(now - test.started < LONGEST_TEST_SECONDS || test.isOverdue) continue;
				test.isOverdue = true;
				kill(child);
			}
		}

		// A test and what it started in its group.
		static void kill(pid_t child) {
			::kill(-child, SIGKILL);
			::kill(child, SIGKILL);
		}

		void count(const runningTest& test, int status) {
			suiteTally& tally = tallies[test.member.suite];
			bool isWhole = false;
			for(const std::string& line : text::split("\n", files::read(test.root + "/results").value_or(""))) {
				if(line.empty()) continue;
				const Json result = Json::parse(line).value;
				if(result.has("passed")) {
					tally.passed += result["passed"].integer();
					isWhole = true;
				} else {
					addFailure(tally, test, result["failed"].text(), result["detail"].text());
				}
			}
			if(!isWhole) addFailure(tally, test, "the test ran to its end", endingWords(test, status));
			tally.left--;
			if(tally.left == 0) showSuite(test.member.suite, tally);
		}

		static std::string endingWords(const runningTest& test, int status) {
			if(test.isOverdue) return "stopped after " + std::to_string(static_cast<int>(LONGEST_TEST_SECONDS)) + " seconds";
			if(WIFSIGNALED(status)) return "ended by signal " + std::to_string(WTERMSIG(status));
			return "ended with exit " + std::to_string(WEXITSTATUS(status)) + " before it was done";
		}

		static void addFailure(suiteTally& tally, const runningTest& test, const std::string& label,
			const std::string& detail) {
			tally.failed++;
			tally.failures += "FAIL [" + nameOf(test.member) + "] " + label + "\n";
			if(!detail.empty()) tally.failures += "  " + text::replace("\n", "\n  ", text::trimRight(detail)) + "\n";
		}

		static void showSuite(const std::string& suite, const suiteTally& tally) {
			console::out(tally.failures + suite + ": " + std::to_string(tally.passed) + " passed, "
				+ std::to_string(tally.failed) + " failed\n");
			console::flush();
		}

		void showSlowest() {
			std::sort(finished.begin(), finished.end(), [](const finishedTest& left, const finishedTest& right) {
				return left.seconds > right.seconds;
			});
			for(std::size_t index = 0; index < std::min(SLOWEST_SHOWN, finished.size()); index++) {
				console::out(text::format("%6.2f s  %s\n", finished[index].seconds, finished[index].name.c_str()));
			}
		}

		bool showTotal() const {
			long long passed = 0;
			long long failed = 0;
			for(const auto& [suite, tally] : tallies) {
				passed += tally.passed;
				failed += tally.failed;
			}
			console::out(std::to_string(tallies.size()) + " suites, " + std::to_string(finished.size()) + " tests, "
				+ std::to_string(passed) + " passed, " + std::to_string(failed) + " failed\n");
			return failed == 0;
		}

		// A test may leave folders closed even to its user.
		static void removeFolder(const std::string& root) {
			process::run({.command = {"chmod", "-R", "u+rwX", root}});
			process::run({.command = {"rm", "-rf", root}});
		}
	};
}

int main(int count, char** given) {
	process::rememberOwnPath(given[0]);
	const runnerOptions options = optionsFrom(Strings(given + 1, given + count));
	const std::vector<testGroup::member> tests = chosenTests(options.chosen);
	if(options.onlyLists) {
		for(const testGroup::member& member : tests) console::out(nameOf(member) + "\n");
		console::flush();
		return 0;
	}
	requireUsableFolder();
	builtPrograms::setFolder(options.programs);
	testEnvironment::set("FT_ZONE", ZONE);
	testEnvironment::set("TZ", MACHINE_ZONE);
	// The session of whoever runs the tests is none of their business.
	testEnvironment::unset("CLAUDE_JOB_DIR");
	endingSignals::catchWith(interrupt);
	const bool isPassed = testRunner(options).run(tests);
	console::flush();
	if(!isPassed) return 1;
	return 0;
}
