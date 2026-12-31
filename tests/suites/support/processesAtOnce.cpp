// Programs and copies of this process that several threads run at the same time, and what the threads share meanwhile.
#include "encoding.h"
#include "files.h"
#include "hash.h"
#include "process.h"
#include "procTable.h"
#include "regex.h"
#include "startedProgram.h"
#include "temporaryFile.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "unreadTails.h"
#include "wallClock.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {
	constexpr int THREADS = 8;

	// Does the work on so many threads at once, each with its number, and waits for all of them.
	void onThreads(int count, const std::function<void(int number)>& work) {
		std::vector<std::thread> threads;
		for(int number = 0; number < count; number++) threads.emplace_back([&work, number]() { work(number); });
		for(std::thread& thread : threads) thread.join();
	}

	bool isGone(pid_t pid) {
		return ::kill(pid, 0) != 0 && errno == ESRCH;
	}

	int sleepFor(double seconds) {
		wallClock::sleep(seconds);
		return 0;
	}

	// What is started while the input of another is still being sent must not keep that input open.
	void inputThatEnds(testCase& test) {
		const std::string input = text::repeat("a line of input\n", 20000);
		const process::call lateReader = {.command = {"/bin/sh", "-c", "sleep 0.5; cat"}, .input = input};
		const auto lateCopy = []() {
			wallClock::sleep(0.5);
			console::out(console::input());
			return 0;
		};
		const std::vector<std::pair<std::string, std::function<process::result()>>> readers = {
			{"a program", [&]() { return process::run(lateReader); }},
			{"a copy", [&]() { return process::runCopy(lateCopy, input); }}};
		const std::vector<std::pair<std::string, std::function<process::result()>>> sleepers = {
			{"a program", []() { return process::run({.command = {"sleep", "3"}}); }},
			{"a copy", []() { return process::runCopy([]() { return sleepFor(3); }, ""); }}};
		for(const auto& [reading, read] : readers) {
			for(const auto& [sleeping, sleep] : sleepers) {
				std::atomic<bool> isAsleep = true;
				std::thread beside([&]() {
					wallClock::sleep(0.2);
					sleep();
					isAsleep = false;
				});
				const process::result ran = read();
				const std::string label = reading + " that reads its input ends while " + sleeping + " sleeps";
				test.check(label, isAsleep);
				test.check(label + ", with all of it", ran.output == input, std::to_string(ran.output.size()) + " bytes");
				beside.join();
			}
		}
	}

	void ownOutput(testCase& test) {
		constexpr int RUNS = 25;
		std::atomic<int> wrong = 0;
		onThreads(THREADS, [&](int number) {
			for(int run = 0; run < RUNS; run++) {
				const int id = number * RUNS + run;
				const std::string name = std::to_string(id);
				const process::result ran = process::run({.command = {"/bin/sh", "-c",
					"cat; echo \"errors of $1\" >&2; exit $(($1 % 100))", "sh", name}, .input = "input of " + name});
				const bool isOwn = ran.output == "input of " + name && ran.errors == "errors of " + name + "\n";
				if(!isOwn || ran.exit != id % 100) wrong++;
			}
		});
		test.same("each of 200 runs has its own output, errors and exit code", wrong.load(), 0);
	}

	void copiesOwnOutput(testCase& test) {
		constexpr int RUNS = 25;
		std::atomic<int> wrong = 0;
		onThreads(THREADS, [&](int number) {
			for(int run = 0; run < RUNS; run++) {
				const std::string name = std::to_string(number * RUNS + run);
				const process::result ran = process::runCopy([&]() {
					const temporaryFile made("copy-");
					console::out(console::input() + wallClock::format("Y", 0, "America/New_York"));
					return 7;
				}, name + " ");
				if(ran.output != name + " 1969" || ran.exit != 7) wrong++;
			}
		});
		test.same("each of 200 copies has its own output and exit code", wrong.load(), 0);
	}

	// One that waits for a thread it does not have would wait forever, so SIGALRM ends it.
	process::result briefCopy(const std::function<void()>& work) {
		constexpr unsigned MOST_SECONDS = 10;
		return process::runCopy([&work]() {
			::alarm(MOST_SECONDS);
			work();
			return 0;
		}, "");
	}

	const std::string& slowlySetUp() {
		static const std::string words = []() {
			wallClock::sleep(0.5);
			return std::string("set up");
		}();
		return words;
	}

	void copyDuringASetup(testCase& test) {
		std::thread beside(slowlySetUp);
		wallClock::sleep(0.2);
		const process::result ran = briefCopy([]() { console::out(slowlySetUp()); });
		beside.join();
		test.same("a copy made while another thread sets up a static ends", ran.signal, 0);
		test.same("and has the static", ran.output, "set up");
	}

	// A pattern not seen before, over enough text to be made machine code.
	void matchNewPattern() {
		static std::atomic<int> count = 0;
		regex::matches("~x" + std::to_string(count++) + "$~", std::string(20000, 'x'));
	}

	// Each of these works under a lock, of ft or of a library, that all threads share.
	void copiesBesideBusyThreads(testCase& test) {
		constexpr int COPIES = 300;
		const std::vector<std::pair<std::string, std::function<void()>>> works = {
			{"make machine code of patterns", matchNewPattern},
			{"convert text", []() { encoding::converted("\xC3\xA9", "ISO-8859-2", "UTF-8"); }},
			{"draw random names", []() { hash::randomHex(6); }},
			{"compute checksums", []() { hash::ofText("text", "sha1"); }},
			{"note unread tails", []() {
				unreadTails::add({"a.gz", "gzip"});
				unreadTails::taken();
			}}};
		for(const auto& [name, work] : works) {
			std::atomic<bool> isOver = false;
			std::vector<std::thread> busy;
			for(int number = 0; number < THREADS; number++) {
				busy.emplace_back([&]() {
					while(!isOver) work();
				});
			}
			int ended = 0;
			while(ended < COPIES && briefCopy(work).signal == 0) ended++;
			isOver = true;
			for(std::thread& thread : busy) thread.join();
			test.same("copies end that " + name + " as 8 threads do", ended, COPIES);
		}
	}

	// What a watcher was told, "started" and "ended" and whether the child was still there to be waited for.
	struct toldOf {
		Strings words;
		std::vector<pid_t> children;
		process::childWatcher watcher = {
			.started = [this](pid_t child) {
				words.push_back("started");
				children.push_back(child);
			},
			.ended = [this](pid_t child) {
				const bool isKept = !children.empty() && children.back() == child && ::kill(child, 0) == 0;
				if(isKept && process::hasEnded(child)) words.push_back("ended");
			}};

		toldOf() = default;
		toldOf(const toldOf&) = delete;
		toldOf& operator=(const toldOf&) = delete;
	};

	void watchedChildren(testCase& test) {
		const Strings once = {"started", "ended"};
		const std::vector<std::pair<std::string, std::function<void()>>> ways = {
			{"a program", []() { process::run({.command = {"true"}}); }},
			{"a program whose time is up", []() { process::run({.command = {"sleep", "30"}, .timeout = 0.1}); }},
			{"a copy, and not of what it runs itself", []() {
				process::runCopy([]() { return process::run({.command = {"true"}}).exit; }, "");
			}}};
		for(const auto& [name, run] : ways) {
			toldOf told;
			process::watchChildren(&told.watcher);
			run();
			process::watchChildren(nullptr);
			test.same("a watcher is told of " + name, told.words, once);
			test.check("which is gone afterwards", !told.children.empty() && isGone(told.children.back()));
		}

		toldOf told;
		process::watchChildren(&told.watcher);
		std::thread([]() { process::run({.command = {"true"}}); }).join();
		process::run({.command = {"no-such-program"}});
		process::watchChildren(nullptr);
		process::run({.command = {"true"}});
		test.check("of no other thread's child, none that did not start, and none once it watches no more", told.words.empty(),
			text::join(" ", told.words));
	}

	void watcherInACopy(testCase& test) {
		toldOf told;
		process::watchChildren(&told.watcher);
		const process::result ran = process::runCopy([&told]() {
			process::run({.command = {"true"}});
			return static_cast<int>(told.words.size());
		}, "");
		process::watchChildren(nullptr);
		test.same("a copy does not tell the watcher of the thread it was made by", ran.exit, 0);
	}

	void blockedSignals(testCase& test) {
		process::result ran;
		std::thread([&ran]() {
			sigset_t every;
			::sigfillset(&every);
			::pthread_sigmask(SIG_SETMASK, &every, nullptr);
			ran = process::run({.command = {"/bin/sh", "-c", "kill -TERM $$; echo it goes on"}});
		}).join();
		test.same("a program heeds the signals its thread blocks", ran.signal, SIGTERM);
		test.same("at once", ran.output, "");
	}

	int openAboveErrors() {
		constexpr int MOST = 256;
		int open = 0;
		for(int descriptor = STDERR_FILENO + 1; descriptor < MOST; descriptor++) {
			open += ::fcntl(descriptor, F_GETFD) >= 0;
		}
		return open;
	}

	void openDescriptors(testCase& test) {
		int ends[2];
		if(::pipe(ends) != 0) test.stop("no pipe");
		test.same("a copy has only its three streams open", process::runCopy(openAboveErrors, "").exit, 0);
		// As a shell gives it to ft in "ft diff <(one) <(other)".
		const std::string said = "said in a pipe";
		if(::write(ends[1], said.data(), said.size()) < 0) test.stop("a pipe that takes nothing");
		::close(ends[1]);
		const std::string path = "/dev/fd/" + std::to_string(ends[0]);
		test.same("a program has the descriptors that this one was given for it",
			process::run({.command = {"cat", path}}).output, said);
		::close(ends[0]);

		if(!process::openPipe(ends)) test.stop("no pipe");
		for(const int end : ends) {
			test.check("a pipe of ft's own stays with it", (::fcntl(end, F_GETFD) & FD_CLOEXEC) != 0);
			::close(end);
		}
	}

	void filesOfThreads(testCase& test) {
		constexpr int FILES = 100;
		test.makeFolder("made");
		const std::string folder = test.pathOf("made");
		std::atomic<int> missing = 0;
		onThreads(THREADS, [&](int) {
			for(int count = 0; count < FILES; count++) {
				const temporaryFile kept("kept-", folder);
				const temporaryFile brief("brief-", folder);
				if(!files::isFile(kept.path()) || !files::isFile(brief.path())) missing++;
			}
		});
		test.same("the temporary files of 8 threads are there", missing.load(), 0);
		test.same("and removed", files::names(folder).value_or(Strings{"unread"}), Strings{});
	}

	int makeFilesForever(const std::string& folder) {
		onThreads(THREADS, [&folder](int) {
			const temporaryFile kept("kept-", folder);
			while(true) const temporaryFile brief("brief-", folder);
		});
		return 0;
	}

	void filesOfAnEndedProcess(testCase& test) {
		constexpr int ROUNDS = 20;
		test.makeFolder("made");
		const std::string folder = test.pathOf("made");
		for(const bool endsWithReader : {false, true}) {
			std::string kind = "a process";
			if(endsWithReader) kind = "a process that ends with its reader";
			int left = 0;
			int endedOtherwise = 0;
			for(int round = 0; round < ROUNDS; round++) {
				startedProgram maker([&]() {
					if(endsWithReader) process::endWithReader(procTable::signalTree);
					return makeFilesForever(folder);
				});
				if(!waitFor([&]() { return files::matching(folder + "/kept-*").size() == THREADS; })) {
					test.stop("the threads make no files");
				}
				maker.signal(SIGTERM);
				endedOtherwise += maker.ending(5).signal != SIGTERM;
				for(const std::string& path : files::matching(folder + "/*")) {
					left++;
					files::removeFile(path);
				}
			}
			test.same("SIGTERM ends " + kind + " while 8 threads make files", endedOtherwise, 0);
			test.same("and leaves none of them", left, 0);
		}
	}

	pid_t pidIn(const testCase& test, const std::string& name) {
		waitFor([&]() { return text::endsWith(test.read(name), "\n"); });
		return static_cast<pid_t>(text::toInteger(text::trim(test.read(name))));
	}

	process::call noted(const std::string& name) {
		return {.command = {"/bin/sh", "-c", "sleep 60 & echo $! > \"$1\"; wait", "sh", name}};
	}

	// Runs a program on one thread and a copy with a temporary file and a program of its own on another.
	int runTwo(const std::string& folder) {
		process::endWithReader(procTable::signalTree);
		onThreads(2, [&folder](int number) {
			if(number == 0) {
				process::run(noted("program"));
			} else {
				process::runCopy([&folder]() {
					const temporaryFile made("copy-", folder);
					return process::run(noted("copy")).exit;
				}, "");
			}
			// No thread goes on after its child was stopped with the process.
			files::write("went-on", "");
		});
		return 0;
	}

	void endedWithTwoChildren(testCase& test) {
		test.makeFolder("made");
		const std::string folder = test.pathOf("made");
		int lost[2];
		if(!process::openPipe(lost)) test.stop("no pipe");
		for(const int signal : {SIGTERM, SIGPIPE}) {
			std::string ending = "SIGTERM";
			if(signal == SIGPIPE) ending = "the loss of its reader";
			for(const char* name : {"program", "copy"}) files::removeFile(name);
			startedProgram both([&]() {
				::close(lost[0]);
				return runTwo(folder);
			}, {.descriptors = {{STDOUT_FILENO, lost[1]}}});
			const pid_t program = pidIn(test, "program");
			const pid_t copy = pidIn(test, "copy");
			if(program <= 0 || copy <= 0) test.stop("the two do not run");
			test.same("the copy has its file", files::names(folder).value_or(Strings()).size(), 1);
			if(signal == SIGTERM) {
				both.signal(signal);
			} else {
				::close(lost[0]);
			}
			test.same(ending + " ends a process with two children", both.ending(8).signal, signal);
			test.check("and what its program started", waitFor([&]() { return isGone(program); }, 5));
			test.check("and what its copy started", waitFor([&]() { return isGone(copy); }, 5));
			test.same("and leaves no temporary file", files::names(folder).value_or(Strings{"unread"}), Strings{});
			test.check("and none of its threads goes on", !files::exists("went-on"));
		}
		::close(lost[1]);
	}

	void readerLostWhileNothingRuns(testCase& test) {
		int ends[2];
		if(!process::openPipe(ends)) test.stop("no pipe");
		startedProgram waiting([&]() {
			::close(ends[0]);
			process::endWithReader(procTable::signalTree);
			files::write("waiting", "");
			return sleepFor(60);
		}, {.descriptors = {{STDOUT_FILENO, ends[1]}}});
		::close(ends[1]);
		if(!waitFor([]() { return files::exists("waiting"); })) test.stop("it does not wait");
		wallClock::sleep(0.2);
		test.check("a process waits while its stdout has a reader", waiting.isRunning());
		::close(ends[0]);
		test.same("and ends without one, though no program runs", waiting.ending(5).signal, SIGPIPE);
	}

	// A signal for a copy that was only just made is not one for the process that made it.
	void signalledCopies(testCase& test) {
		startedProgram maker([]() {
			constexpr int ROUNDS = 300;
			process::endWithReader(procTable::signalTree);
			const process::childWatcher ending = {.started = [](pid_t child) { ::kill(child, SIGTERM); }, .ended = nullptr};
			process::watchChildren(&ending);
			int stopped = 0;
			for(int round = 0; round < ROUNDS; round++) {
				stopped += process::runCopy([]() { return sleepFor(30); }, "").signal == SIGTERM;
			}
			if(stopped != ROUNDS) return 1;
			return 0;
		});
		test.same("a signal ends the new copy alone", maker.ending(20).exit, 0);
	}

	void zonesOfThreads(testCase& test) {
		constexpr long long EPOCH = 1700000000;
		constexpr int DATES = 2000;
		if(!wallClock::isZone("America/New_York") || !wallClock::isZone("Asia/Tokyo")) return;
		const std::string before = process::environmentValue("TZ");
		std::atomic<int> wrong = 0;
		onThreads(THREADS, [&](int number) {
			for(int count = 0; count < DATES; count++) {
				if(number % 2 == 0 && wallClock::format("H:i T", EPOCH, "America/New_York") != "17:13 EST") wrong++;
				if(number % 2 == 1 && wallClock::format("H:i T", EPOCH, "Asia/Tokyo") != "07:13 JST") wrong++;
			}
			const process::result ran = process::run({.command = {"/bin/sh", "-c", "printf %s \"$TZ\""}});
			if(ran.output != before) wrong++;
		});
		test.same("each thread has its dates in its own zone, and its programs have the zone of ft", wrong.load(), 0);
		test.same("which is as it was", process::environmentValue("TZ"), before);
	}

	void outputOfThreads(testCase& test) {
		constexpr int LINES = 5000;
		const std::string line = "one whole line";
		startedProgram writer([&line]() {
			onThreads(THREADS, [&line](int) {
				for(int count = 0; count < LINES; count++) console::out(line + "\n");
			});
			console::flush();
			return 0;
		}, {.isSpokenTo = true});
		const std::string written = writer.rest();
		test.check("what 8 threads print comes out whole", written == text::repeat(line + "\n", THREADS * LINES),
			std::to_string(written.size()) + " bytes");
	}

	const testGroup GROUP("support", {{"input that ends beside another program", inputThatEnds},
		{"output of 200 runs at once", ownOutput}, {"output of 200 copies at once", copiesOwnOutput},
		{"a copy during the setup of a static", copyDuringASetup},
		{"copies beside busy threads", copiesBesideBusyThreads},
		{"watched children", watchedChildren}, {"a watcher in a copy", watcherInACopy},
		{"signals a thread blocks", blockedSignals}, {"descriptors of a child", openDescriptors},
		{"temporary files of threads", filesOfThreads}, {"temporary files of an ended process", filesOfAnEndedProcess},
		{"a process ended with two children", endedWithTwoChildren},
		{"a reader lost while nothing runs", readerLostWhileNothingRuns}, {"signalled copies", signalledCopies},
		{"zones of threads", zonesOfThreads}, {"output of threads", outputOfThreads}});
}
