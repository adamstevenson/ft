#include "jobTool.h"

#include "callCancel.h"
#include "cappedRun.h"
#include "exitStatus.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "givenValue.h"
#include "jobStore.h"
#include "jobWatcher.h"
#include "numbers.h"
#include "procTable.h"
#include "programTools.h"
#include "regex.h"
#include "toolMentions.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <functional>
#include <unistd.h>

namespace {
	using jobs = std::vector<backgroundJob>;

	const Strings ACTIONS = {"start", "status", "log", "stop", "clean"};
	constexpr double POLL_SECONDS = 0.05;
	// How long start gives a program that fails at once (a port in use, a missing file) to do so.
	constexpr double SETTLE = 1;
	// How long stop gives a job to end by TERM before KILL, when the call does not say, and how much longer it waits
	// for the watcher to record the ending.
	constexpr double DEFAULT_GRACE = 3;
	constexpr double STOP_WAIT = 3;
	// What ft_kill gets for a grace of 0, with which it would send no KILL.
	constexpr double LEAST_GRACE = 0.01;
	// How long a process that a stopped job left, such as one that cleans up after it, gets to end by itself.
	constexpr double CLEANUP_WAIT = 0.5;
	// How many of the processes left are named.
	constexpr std::size_t NAMED_LEFT = 3;
	constexpr std::size_t TAIL_LINES = 10;
	constexpr long long TAIL_BYTES = 65536;
	constexpr long long DEFAULT_LOG_LINES = 100;
	// The most one log read takes in; older unread output is skipped and said to be.
	constexpr long long LOG_READ_CAP = 1048576;
	constexpr std::size_t LINE_CLIP = 300;

	// The first line is the verdict, the rest the body.
	ftResult reply(const Strings& lines, const std::string& data, const Strings& logs) {
		ftResult result;
		result.verdict = lines[0];
		result.body = text::join("\n", Strings(lines.begin() + 1, lines.end()));
		result.data = data;
		result.files = logs;
		return result;
	}

	void waitUntil(const std::function<bool()>& holds, double seconds) {
		const double deadline = wallClock::preciseNow() + seconds;
		while(!holds() && wallClock::preciseNow() < deadline) wallClock::sleep(POLL_SECONDS);
	}

	bool hasEnded(const std::string& folder) {
		return files::isFile(folder + "/ended.json");
	}

	// Nobody waits for the answer of a call taken back, and the calls after it wait for its end.
	void awaitEnding(const std::string& folder, double seconds) {
		waitUntil([&]() { return hasEnded(folder) || callCancel::isAsked(); }, seconds);
	}

	double secondsRun(const backgroundJob& job) {
		double end = wallClock::preciseNow();
		if(job.end) end = job.end->at;
		return std::max(0.0, end - job.started);
	}

	std::string runtimeOf(const backgroundJob& job) {
		const double seconds = secondsRun(job);
		if(seconds < 60) return duration::measured(seconds);
		return duration::age(static_cast<long long>(seconds));
	}

	std::string endingText(const backgroundJob::ending& ending) {
		if(ending.signal > 0) return exitStatus::killedBy(ending.signal);
		const std::string words = "exited with code " + std::to_string(ending.exit);
		const std::string meaning = exitStatus::meaning(ending.exit);
		if(meaning.empty()) return words;
		return words + ", " + meaning;
	}

	// "running 4m02s, pid 4312", "exited with code 0 after 12.0s", "killed by SIGTERM after 3.1s", or the words for a
	// job whose ending nobody saw.
	std::string stateText(const backgroundJob& job) {
		if(job.pid == 0 && job.isRunning()) return "starting, with no pid yet";
		if(job.isRunning()) return "running " + runtimeOf(job) + ", pid " + std::to_string(job.pid);
		if(!job.end) return "gone; how it ended was not recorded";
		return endingText(*job.end) + " after " + runtimeOf(job);
	}

	std::string stateWord(const backgroundJob& job) {
		if(job.pid == 0 && job.isRunning()) return "starting";
		if(job.isRunning()) return "running";
		if(!job.end) return "lost";
		if(job.end->signal > 0) return exitStatus::signalName(job.end->signal);
		return "exit " + std::to_string(job.end->exit);
	}

	// "web TAB running TAB 4312 TAB 242.5 TAB php -S 127.0.0.1:8000": raw values, for ft_stats and ft_tally.
	std::string recordOf(const backgroundJob& job) {
		const std::string seconds = numbers::roundedText(secondsRun(job), 1);
		return text::join("\t", {job.id, stateWord(job), std::to_string(job.pid), seconds, job.display}) + "\n";
	}

	// What a terminal still shows of a line that a progress bar wrote over again and again, from its start each time.
	std::string shownPart(const std::string& line) {
		const std::string written = text::trimRight(line, "\r");
		return utf8Text::clipped(written.substr(written.rfind('\r') + 1), LINE_CLIP);
	}

	Strings lastShown(const Strings& lines, std::size_t count) {
		Strings shown;
		for(std::size_t at = lines.size() - std::min(count, lines.size()); at < lines.size(); at++) {
			shown.push_back(shownPart(lines[at]));
		}
		return shown;
	}

	// The last lines of the log. The first line of a read that began mid-line is dropped, unless there is no other.
	Strings lastLines(const backgroundJob& job, std::size_t count) {
		const long long start = std::max(0LL, files::size(job.log()) - TAIL_BYTES);
		Strings lines = textLines::of(files::readPart(job.log(), start, TAIL_BYTES).value_or(""));
		if(start > 0 && lines.size() > 1) lines.erase(lines.begin());
		return lastShown(lines, count);
	}

	ftResult withTail(Strings lines, const backgroundJob& job, const std::string& data) {
		lines.push_back("log: " + job.log());
		const Strings tail = lastLines(job, TAIL_LINES);
		if(tail.empty()) {
			lines.push_back("no output yet");
		} else {
			lines.push_back("last output:");
		}
		givenValue::append(lines, tail);
		return reply(lines, data, {job.log()});
	}

	// The beginning of a long command; the status of one job shows all of it.
	std::string shownCommand(const backgroundJob& job) {
		return utf8Text::clipped(job.display, procTable::CLIP);
	}

	// The session that a job's watcher began for it. What the job started is in it even when its own parent has ended.
	struct jobSession {
		// 0 when the job's process has gone.
		long long id = 0;
		long long watcher = 0;
	};

	jobSession sessionOf(const backgroundJob& job) {
		const std::optional<runningProcess> process = procTable::withoutCommand(job.pid);
		if(!process || process->startTicks != job.startTicks) return {};
		return {process->session, process->parent};
	}

	// Every process of the session but the watcher, which has yet to record the ending. None of this server's own session,
	// which may hold its callers.
	Processes membersOf(const jobSession& session) {
		if(session.id == 0 || session.id == ::getsid(0)) return {};
		Processes members = procTable::everyone();
		std::erase_if(members, [&](const runningProcess& process) {
			return process.session != session.id || process.pid == session.watcher || procTable::hasExited(process);
		});
		return members;
	}

	// The job's process, every process under it, as a dev server's workers die with it, and those of its session that are
	// no longer under it. None when the job's process has gone.
	Processes processesOf(const backgroundJob& job, const jobSession& session) {
		if(session.id == 0) return {};
		const Pids tree = procTable::treeOf(job.pid);
		Pids roots = {job.pid};
		for(const runningProcess& member : membersOf(session)) {
			if(!holdsPid(tree, member.pid)) roots.push_back(member.pid);
		}
		Processes processes;
		for(const long long pid : procTable::treesOf(roots)) {
			const std::optional<runningProcess> process = procTable::withoutCommand(pid);
			if(process && !procTable::hasExited(*process)) processes.push_back(*process);
		}
		return processes;
	}

	Pids pidsOf(const Processes& processes) {
		Pids pids;
		for(const runningProcess& process : processes) pids.push_back(process.pid);
		return pids;
	}

	// Those of a job's processes that still run, and those started in its session since.
	Processes leftOf(Processes processes, const jobSession& session) {
		std::erase_if(processes, [](const runningProcess& process) { return !procTable::stillRuns(process); });
		const Pids known = pidsOf(processes);
		for(const runningProcess& member : membersOf(session)) {
			if(!holdsPid(known, member.pid)) processes.push_back(member);
		}
		return processes;
	}

	// ", but 1 of its processes still runs: pid 12 node worker.js; ft_kill pids=[12] grace=3 ends it"
	std::string leftWords(Processes left) {
		for(runningProcess& process : left) process.command = procTable::commandOrName(process.pid);
		Strings pids;
		for(const long long pid : pidsOf(left)) pids.push_back(std::to_string(pid));
		std::string object = "it";
		if(left.size() > 1) object = "them";
		return ", but " + quantity::of(left.size(), "of its processes still runs", "of its processes still run") + ": "
			+ procTable::named(left, NAMED_LEFT) + toolMentions::advice("; ft_kill pids=[" + text::join(",", pids)
			+ "] grace=" + numbers::shown(DEFAULT_GRACE) + " ends " + object);
	}

	// The folder whose jobs a call sees: its base, resolved, or '' for every job.
	std::string scopeOf(const Json& arguments) {
		const std::string base = givenValue::base(arguments);
		if(!text::startsWith(base, "/")) return "";
		return files::resolved(base).value_or(base);
	}

	// The jobs of one call, read once.
	struct jobListing {
		std::string scope;
		jobs all;
		// Those that run in the scope or below it.
		jobs visible;
	};

	jobListing listingFor(const std::string& scope) {
		const jobs all = jobStore::all();
		jobs visible = all;
		std::erase_if(visible, [&](const backgroundJob& job) {
			return !scope.empty() && !files::isAtOrInside(job.workingFolder, scope);
		});
		return {scope, all, visible};
	}

	Strings foldersOf(const jobs& listed) {
		Strings folders;
		for(const backgroundJob& job : listed) folders.push_back(job.workingFolder);
		return folders;
	}

	jobs named(jobs listed, const std::string& id) {
		std::erase_if(listed, [&](const backgroundJob& job) { return job.id != id; });
		return listed;
	}

	std::string scopeWords(const std::string& scope) {
		if(scope.empty()) return "";
		return " in " + scope;
	}

	// "the jobs are web, build", or where a job of that name runs outside the caller's folder.
	std::string knownJobs(const std::string& id, const jobListing& listing) {
		const jobs elsewhere = named(listing.all, id);
		if(!elsewhere.empty()) {
			return "a job " + id + " belongs to " + briefList::of(foldersOf(elsewhere)) + "; call with that base to reach it";
		}
		Strings ids;
		for(const backgroundJob& job : listing.visible) ids.push_back(job.id);
		if(ids.empty()) return "there are no jobs" + scopeWords(listing.scope);
		return "the jobs are " + briefList::of(ids);
	}

	// The job of that name among those the caller sees. One that runs in the caller's own folder wins over one
	// below it; two below it are ambiguous, and a job of that name only elsewhere is named with its folder, so the caller
	// knows which base reaches it.
	backgroundJob requiredJob(const Json& arguments, const jobListing& listing) {
		const std::string id = givenValue::text(arguments, "id");
		if(id.empty()) fail("ft_job: id is required for this action; status with no id lists the jobs");
		const jobs matches = named(listing.visible, id);
		if(matches.empty()) fail("ft_job: no job " + id + scopeWords(listing.scope) + "; " + knownJobs(id, listing));
		if(matches.size() == 1) return matches[0];
		const auto own = std::ranges::find(matches, listing.scope, &backgroundJob::workingFolder);
		if(own != matches.end()) return *own;
		fail("ft_job: " + std::to_string(matches.size()) + " jobs are called " + id
			+ ", in " + briefList::of(foldersOf(matches))
			+ "; call with the base of the one you mean");
	}

	void refuseRunning(const backgroundJob& job, const std::string& advice) {
		if(!job.isRunning()) return;
		std::string state = "running (pid " + std::to_string(job.pid) + ")";
		if(job.pid == 0) state = "being started by another call";
		fail("ft_job: job " + job.id + " is " + state + "; " + advice);
	}

	// php is allowed here though ft_exec sends it to ft_run: ft_run cannot leave a server running.
	std::string locatedProgram(const Strings& line, const std::string& base) {
		if(line[0] == "php") return cappedRun::onPath("ft_job", "php");
		return programExec::located(line, base, "ft_job");
	}

	void forget(const backgroundJob& job) {
		if(jobStore::forget(job)) return;
		fail("ft_job: cannot remove " + job.folder + ": " + files::lastProblem());
	}

	std::string numberedId(const std::string& program, const std::string& base) {
		std::string stem = regex::replace("~[^\\w.-]~", "", files::nameOf(program));
		if(!regex::matches("~^[A-Za-z]~", stem)) stem = "job" + stem;
		int number = 1;
		while(files::isFolder(jobStore::folderOf(base, stem + "-" + std::to_string(number)))) number++;
		return stem + "-" + std::to_string(number);
	}

	// The id asked for, or the program's name numbered. A finished job of the same name in the same folder is replaced; a
	// running one is refused, since two jobs of one name there could not be told apart. A job of that name in another
	// folder is another session's and no obstacle.
	std::string freshId(const std::string& requested, const std::string& program, const std::string& base) {
		if(requested.empty()) return numberedId(program, base);
		if(!regex::matches("~^[A-Za-z][\\w.-]{0,39}$~D", requested)) {
			fail("ft_job: id " + requested + " must start with a letter, then up to 39 letters, digits, _ . or -");
		}
		const std::optional<backgroundJob> existing = jobStore::load(jobStore::folderOf(base, requested));
		if(existing) {
			refuseRunning(*existing, "stop it first, or give another id");
			forget(*existing);
		}
		return requested;
	}

	// The command as a reader would type it: an argument with a space or a quote is quoted.
	std::string displayed(const std::string& program, const Strings& arguments) {
		std::string line = program;
		for(const std::string& argument : arguments) {
			if(argument.empty() || argument.find_first_of(" \t\n\v\f\r\"'\\") != text::npos) {
				line += " " + Json(argument).plain();
			} else {
				line += " " + argument;
			}
		}
		return line;
	}

	// The content of a job's file. A folder or a word of the command that is not UTF-8 has no form in it, and a
	// job stored without them could be found by no later call.
	std::string encodedJob(const Json& job) {
		const std::optional<std::string> content = job.encoded(Json::PLAIN);
		const std::string folder = job["cwd"].text();
		if(!content) fail("ft_job: " + folder + " or the command is not UTF-8 text, so the job cannot be kept");
		return *content;
	}

	void storeJob(const std::string& folder, const std::string& content) {
		if(jobStore::writeWhole(folder + "/job.json", content)) return;
		fail("ft_job: cannot write " + folder + "/job.json: " + files::lastProblem());
	}

	// The folder of a new job, its name the one asked for or the program's, with the job stored in it.
	std::string claimedFolder(const std::string& requested, const std::string& program, const std::string& base,
		const std::string& content) {
		const jobStore::lock lock;
		const std::string folder = jobStore::folderOf(base, freshId(requested, program, base));
		if(!files::makeFolder(folder, 0700, true)) fail("ft_job: cannot make " + folder + ": " + files::lastProblem());
		storeJob(folder, content);
		return folder;
	}

	// Waits until the watcher has written the program's pid.
	void awaitStart(const std::string& folder) {
		const std::string pidFile = folder + "/pid";
		waitUntil([&]() { return files::isFile(pidFile) || hasEnded(folder); }, jobStore::START_SECONDS);
		if(files::isFile(pidFile)) return;
		fail("ft_job: the program did not start within " + numbers::shown(jobStore::START_SECONDS) + "s; see "
			+ folder + "/output.log");
	}

	// Ends a job whose start the client took back, and forgets it, as nobody was told of it. The watcher records the
	// ending first, or it would write into a folder that is being removed.
	void withdraw(const std::string& folder) {
		const std::optional<backgroundJob> started = jobStore::load(folder);
		if(!started) return;
		const jobSession session = sessionOf(*started);
		const Processes processes = processesOf(*started, session);
		waitUntil([&]() {
			const Pids left = pidsOf(leftOf(processes, session));
			for(const long long pid : left) procTable::stopTree(static_cast<pid_t>(pid));
			return left.empty() && hasEnded(folder);
		}, STOP_WAIT);
		const jobStore::lock lock;
		const std::optional<backgroundJob> ended = jobStore::load(folder);
		// Another server may have put a job in its place.
		if(!ended || ended->pid != started->pid || ended->startTicks != started->startTicks) return;
		if(!ended->isRunning()) forget(*ended);
	}

	// "started job web (pid 4312): php -S 127.0.0.1:8000; running after 1.0s", the log's path and the output so far,
	// so a server that failed at once says why in the same answer.
	ftResult start(const Json& arguments, const std::string& base) {
		if(base.empty() || !files::isFolder(base)) {
			fail("ft_job start: base is required, the absolute directory the program runs in");
		}
		const Strings line = programExec::commandLine(arguments, "ft_job start");
		const std::string& program = line[0];
		if(program.empty()) fail("ft_job start: command is required, a program such as npm or php");
		const Strings words(line.begin() + 1, line.end());
		Strings command = {locatedProgram(line, base)};
		givenValue::append(command, programExec::argumentsOf(line));
		givenValue::refuseNullBytes(command);
		const Json stored = Json::object({{"argv", command}, {"display", displayed(program, words)}, {"cwd", base},
			{"started", wallClock::preciseNow()}});
		const std::string folder = claimedFolder(givenValue::text(arguments, "id"), program, base, encodedJob(stored));
		if(!files::append(folder + "/output.log", "")) {
			fail("ft_job: cannot write " + folder + "/output.log: " + files::lastProblem());
		}
		jobWatcher::launch(folder);
		awaitStart(folder);
		awaitEnding(folder, SETTLE);
		if(callCancel::isAsked()) withdraw(folder);
		callCancel::stopIfAsked();
		const backgroundJob job = jobStore::load(folder).value_or(backgroundJob());
		std::string state = stateText(job);
		if(job.isRunning()) state = "running after " + runtimeOf(job);
		const std::string pid = std::to_string(job.pid);
		return withTail({"started job " + job.id + " (pid " + pid + "): " + shownCommand(job) + "; " + state}, job,
			job.id + "\t" + pid + "\n");
	}

	ftResult statusOfOne(const backgroundJob& job) {
		const std::string command = "command: " + job.display + " (in " + job.workingFolder + ")";
		return withTail({"job " + job.id + ": " + stateText(job), command}, job, recordOf(job));
	}

	ftResult statusOfAll(const jobListing& listing) {
		const jobs& listed = listing.visible;
		const long long elsewhere = static_cast<long long>(listing.all.size() - listed.size());
		std::string elsewhereNote;
		if(elsewhere > 0) {
			elsewhereNote = quantity::of(elsewhere, "job belongs", "jobs belong")
				+ " to other directories, not shown; call with their base to see them";
		}
		if(listed.empty()) {
			if(elsewhere == 0) return ftResult::nothing("no jobs; start one with action start");
			return ftResult::nothing("no jobs in " + listing.scope + "; start one with action start (" + elsewhereNote + ")");
		}
		const long long running = std::ranges::count_if(listed, &backgroundJob::isRunning);
		const long long count = static_cast<long long>(listed.size());
		Strings lines = {quantity::of(count, "job", "jobs") + ": " + std::to_string(running) + " running, "
			+ std::to_string(count - running) + " ended"};
		std::string data;
		Strings logs;
		for(const backgroundJob& job : listed) {
			lines.push_back(job.id + "  " + stateText(job) + "  " + shownCommand(job));
			for(const std::string& line : lastLines(job, 1)) lines.push_back("    > " + line);
			data += recordOf(job);
			logs.push_back(job.log());
		}
		ftResult result = reply(lines, data, logs);
		if(!elsewhereNote.empty()) result.notes.push_back(elsewhereNote);
		return result;
	}

	struct unreadOutput {
		// As it was when its log was read.
		backgroundJob job;
		std::string text;
		// The line a running job has not ended yet, which the next read gives again.
		std::string unfinished;
		long long skippedBytes = 0;
		// Why the cursor could not be moved past the text, '' when it was.
		std::string problem;
	};

	// The log's text since the last read, with the cursor moved past it. Of two servers that read at once, the second
	// waits and gets what came after the first; the job may have ended or been replaced meanwhile, so it is read again.
	unreadOutput takeUnread(const backgroundJob& listed) {
		const jobStore::lock lock;
		const std::optional<backgroundJob> found = jobStore::load(listed.folder);
		if(!found) fail("ft_job: job " + listed.id + " was forgotten by another call");
		const backgroundJob& job = *found;
		const std::string cursorFile = job.folder + "/cursor";
		const long long size = files::size(job.log());
		long long cursor = text::toInteger(files::read(cursorFile).value_or(""));
		if(cursor > size) cursor = 0;
		unreadOutput unread;
		unread.job = job;
		unread.skippedBytes = std::max(0LL, size - cursor - LOG_READ_CAP);
		const long long start = cursor + unread.skippedBytes;
		unread.text = files::readPart(job.log(), start, static_cast<std::size_t>(size - start)).value_or("");
		if(job.isRunning()) {
			const std::size_t whole = unread.text.rfind('\n') + 1;
			unread.unfinished = unread.text.substr(whole);
			unread.text.resize(whole);
		}
		if(unread.text.empty()) return unread;
		const std::string end = std::to_string(start + static_cast<long long>(unread.text.size()));
		if(!jobStore::writeWhole(cursorFile, end)) {
			unread.problem = cursorFile + " cannot be written: " + files::lastProblem();
		}
		return unread;
	}

	std::string lastLinesNote(std::size_t shown, std::size_t total, const std::string& log) {
		return "only the last " + std::to_string(shown) + " of " + quantity::of(total, "line", "lines")
			+ " fit in this answer; " + log + " has the rest";
	}

	// The answer of a log with the last of its lines that fit, at least one. The total counts those not asked for too.
	ftResult lastWithin(const ftResult& whole, std::size_t total, const std::string& log, std::size_t bytes) {
		const Strings lines = text::split("\n", whole.body);
		const std::size_t noteBytes = (ftResult::NOTE_PREFIX + lastLinesNote(total, total, log) + "\n").size();
		const std::size_t besides = whole.text().size() - whole.body.size() + noteBytes;
		const std::size_t room = bytes - std::min(bytes, besides);
		std::size_t first = lines.size() - 1;
		std::size_t used = lines[first].size();
		while(first > 0 && used + lines[first - 1].size() + 1 <= room) {
			first--;
			used += lines[first].size() + 1;
		}
		ftResult shorter = whole;
		shorter.body = text::join("\n", Strings(lines.begin() + static_cast<std::ptrdiff_t>(first), lines.end()));
		shorter.notes.push_back(lastLinesNote(lines.size() - first, total, log));
		return shorter;
	}

	// The lines since the last log call. The data is every one of them; the text shows the last of them, since the newest
	// output is what a reader checks first.
	ftResult readLog(const backgroundJob& listed, const Json& arguments) {
		const std::size_t limit = static_cast<std::size_t>(std::max(1LL, givenValue::integer(arguments, "lines",
			DEFAULT_LOG_LINES)));
		const unreadOutput unread = takeUnread(listed);
		const backgroundJob& job = unread.job;
		const Strings lines = textLines::of(unread.text);
		if(lines.empty() && unread.unfinished.empty()) {
			return ftResult::nothing("no new output from job " + job.id + " since the last read; " + stateText(job));
		}
		const std::string fresh = quantity::of(lines.size(), "new line", "new lines");
		Strings shown = {"job " + job.id + ", " + stateText(job) + ": " + fresh};
		givenValue::append(shown, lastShown(lines, limit));
		std::string data;
		if(!lines.empty()) data = text::join("\n", lines) + "\n";
		ftResult result = reply(shown, data, {job.log()});
		if(!unread.unfinished.empty()) {
			result.notes.push_back("a line without its end yet, which the next log gives whole: "
				+ shownPart(unread.unfinished));
		}
		if(unread.skippedBytes > 0) {
			result.notes.push_back("skipped " + byteSize::label(unread.skippedBytes) + " of older unread output; it is in "
				+ job.log());
		}
		if(!unread.problem.empty()) {
			result.notes.push_back("the next log shows these lines again, as " + unread.problem);
		}
		if(!lines.empty()) {
			result.within = [whole = result, total = lines.size(), log = job.log()](std::size_t bytes) {
				return lastWithin(whole, total, log, bytes);
			};
		}
		if(lines.size() > limit) {
			result.notes.push_back("showing the last " + std::to_string(limit) + " of them; " + job.log()
				+ " has the rest");
		}
		return result;
	}

	ftResult notRunning(const backgroundJob& job) {
		return reply({"job " + job.id + " is not running: " + stateText(job)}, recordOf(job), {job.log()});
	}

	// Another server may have put a job in the place of a listed one, so each is read again under the lock.
	ftResult forgetFinished(const jobs& listed) {
		const jobStore::lock lock;
		Strings forgotten;
		Strings kept;
		Strings failures;
		std::string data;
		for(const backgroundJob& before : listed) {
			const std::optional<backgroundJob> found = jobStore::load(before.folder);
			if(!found) continue;
			const backgroundJob& job = *found;
			if(job.isRunning()) {
				kept.push_back(job.id);
				continue;
			}
			if(!jobStore::forget(job)) {
				failures.push_back("cannot remove " + job.folder + ": " + files::lastProblem());
				continue;
			}
			forgotten.push_back(job.id);
			data += job.id + "\n";
		}
		std::string sentence = "forgot " + quantity::of(forgotten.size(), "finished job",
			"finished jobs");
		if(!forgotten.empty()) sentence += ": " + briefList::of(forgotten);
		if(!kept.empty()) sentence += "; kept " + std::to_string(kept.size()) + " running: " + briefList::of(kept);
		if(!failures.empty()) fail("ft_job: " + sentence + "; " + briefList::of(failures));
		return reply({sentence}, data, {});
	}

	ftResult clean(const Json& arguments, const jobListing& listing) {
		if(givenValue::text(arguments, "id").empty()) return forgetFinished(listing.visible);
		const jobStore::lock lock;
		const backgroundJob listed = requiredJob(arguments, listing);
		const backgroundJob job = jobStore::load(listed.folder).value_or(listed);
		refuseRunning(job, "stop it first");
		forget(job);
		return reply({"forgot job " + job.id + ", " + stateText(job)}, job.id + "\n", {});
	}
}

ftResult jobTool::run(const Json& arguments) const {
	std::string action = "status";
	if(!arguments["action"].isNull()) action = givenValue::text(arguments, "action");
	if(!text::isOneOf(action, ACTIONS)) fail("ft_job: action is start, status, log, stop or clean, not " + action);
	const std::string scope = scopeOf(arguments);
	if(action == "start") return start(arguments, scope);
	const jobListing listing = listingFor(scope);
	if(action == "clean") return clean(arguments, listing);
	if(action == "status" && givenValue::text(arguments, "id").empty()) return statusOfAll(listing);
	const backgroundJob job = requiredJob(arguments, listing);
	if(action == "log") return readLog(job, arguments);
	if(action == "stop") return stop(job, arguments);
	return statusOfOne(job);
}

// ft_kill's answer for the job's processes is part of the reply: TERM, then KILL after the grace, and never ft
// itself or its callers. A process left running is its exit 1, which the reply gives as well.
ftResult jobTool::stop(const backgroundJob& job, const Json& arguments) const {
	if(!job.isRunning()) return notRunning(job);
	if(job.pid == 0) fail("ft_job: job " + job.id + " is being started by another call; stop it after that one");
	const double grace = givenValue::real(arguments, "grace", DEFAULT_GRACE);
	double killGrace = grace;
	if(grace == 0) killGrace = LEAST_GRACE;
	const jobSession session = sessionOf(job);
	const Processes processes = processesOf(job, session);
	if(processes.empty()) {
		awaitEnding(job.folder, STOP_WAIT);
		return notRunning(jobStore::load(job.folder).value_or(job));
	}
	const Pids pids = pidsOf(processes);
	std::string signaled;
	const std::optional<ftError> failure = failureOf([&]() {
		const Json::List given(pids.begin(), pids.end());
		signaled = text::trim(kill(Json::object({{"pids", given}, {"grace", killGrace}})).text());
	});
	if(failure) signaled = failure->message;
	awaitEnding(job.folder, grace + STOP_WAIT);
	callCancel::stopIfAsked();
	const backgroundJob stopped = jobStore::load(job.folder).value_or(job);
	std::string sentence = "job " + job.id + " still runs after stop: " + stateText(stopped);
	if(!stopped.isRunning()) {
		Processes left;
		waitUntil([&]() {
			left = leftOf(processes, session);
			return left.empty() || callCancel::isAsked();
		}, CLEANUP_WAIT);
		callCancel::stopIfAsked();
		std::string ending = ftReport::DONE;
		if(!left.empty()) ending = leftWords(left);
		sentence = "stopped job " + job.id + ": " + stateText(stopped) + ending;
	}
	return reply({sentence, signaled}, recordOf(stopped), {job.log()});
}
