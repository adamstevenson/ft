#include "argParser.h"
#include "commandPattern.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "flagsOnly.h"
#include "ftReport.h"
#include "hiddenPath.h"
#include "logReader.h"
#include "portHolders.h"
#include "processSubject.h"
#include "shownPath.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr long long DEFAULT_LINES = 10;
	constexpr long long MOST_LINES = 200;
	constexpr std::size_t LOG_LINE_CLIP = 300;
	constexpr std::size_t PIDFILE_CLIP = 40;
	constexpr std::size_t NAMED_PIDS = 3;

	// What was learned about one daemon: its processes, every pid that belongs to it, them and all under them, the facts
	// that check out, the problems, and why it counts as not running when it does.
	class serviceFindings {
	public:
		void findByPattern(const std::string& rawPattern);
		void checkPidfile(const std::string& path, bool hasPattern);
		void checkPort(long long port);
		// "127.0.0.1:9001 (tcp)" for each socket the daemon's processes listen on, with a co-binding warning for a port
		// not already checked.
		void findListening();
		void readLog(const std::string& path, long long count);

		bool isRunning() const { return !processes.empty() || !unseenHolder.empty(); }
		std::string verdict() const;
		void print() const;

	private:
		Processes processes;
		Pids family;
		// Where a daemon asked for by its port alone listens, when this user may not see its process.
		std::string unseenHolder;
		Strings facts;
		Strings problems;
		Strings absences;
		Strings endpoints;
		Strings log;
		long long checkedPort = 0;

		void adopt(const Processes& found);
		void adoptHolders(const portHolders& holders);
		void addPidfileTrouble(const std::string& trouble);
		void addFreePort(const portHolders& holders);
		void addStrangers(const portHolders& holders);
		std::string runningText() const;
		std::string childText(long long pid) const;
	};

	void serviceFindings::adopt(const Processes& found) {
		Pids roots;
		for(const runningProcess& process : found) roots.push_back(process.pid);
		processes = found;
		family = procTable::treesOf(roots);
	}

	// The matching processes that run under no other match: a pre-forking server's workers count as the server, but two
	// separate copies are a problem.
	void serviceFindings::findByPattern(const std::string& rawPattern) {
		commandPattern pattern(rawPattern);
		adopt(procTable::matchingOthers(pattern));
		if(processes.empty()) {
			absences.push_back(processSubject::noneMatch(rawPattern) + pattern.uncheckedClause());
			return;
		}
		if(pattern.hasUnchecked()) problems.push_back(pattern.uncheckedWords());
		std::erase_if(processes, [&](const runningProcess& process) { return holdsPid(family, process.parent); });
		if(processes.size() < 2) return;
		problems.push_back(std::to_string(processes.size()) + " separate processes match '" + rawPattern + "' ("
			+ procTable::named(processes, NAMED_PIDS) + "): an old copy may still be running beside a new one");
	}

	void serviceFindings::checkPidfile(const std::string& path, bool hasPattern) {
		const std::string pidfile = "pidfile " + shownPath::of(path);
		ftReport::file(path);
		const std::optional<std::string> written = files::read(path);
		if(!written) return addPidfileTrouble(pidfile + " cannot be read: " + files::lastProblem());
		// Some daemons write more below their pid, such as their folder and port.
		const std::string content = text::trim(text::split("\n", text::trim(*written), 2)[0]);
		if(!text::isDigits(content)) {
			return addPidfileTrouble(pidfile + " holds '" + utf8Text::clipped(content, PIDFILE_CLIP) + "', not a pid");
		}
		const long long pid = text::toInteger(content);
		const std::string saying = pidfile + " says " + std::to_string(pid);
		const std::optional<runningProcess> process = procTable::byPid(pid);
		if(!process) return addPidfileTrouble(saying + ", which is not running (stale)");
		if(!procTable::stillRuns(*process)) {
			return addPidfileTrouble(saying + ", which has exited (a zombie: its parent has not collected it)");
		}
		if(!hasPattern) {
			adopt({*process});
			facts.push_back(saying + ": running");
		} else if(holdsPid(family, pid)) {
			facts.push_back(saying + ": agrees");
		} else {
			problems.push_back(saying + ", which is not the matching process: " + processSubject::of(*process));
		}
	}

	// A pidfile that names no running process is a problem beside a running daemon, and the reason it counts as not
	// running otherwise.
	void serviceFindings::addPidfileTrouble(const std::string& trouble) {
		if(isRunning()) {
			problems.push_back(trouble);
		} else {
			absences.push_back(trouble);
		}
	}

	void serviceFindings::checkPort(long long port) {
		checkedPort = port;
		const portHolders holders = portHolders::onPort(port, socketTable::PROTOCOLS);
		if(!holders.isHeld()) return addFreePort(holders);
		// Whoever holds the port is not the daemon that a pattern or pidfile named and did not find.
		if(!absences.empty()) {
			absences.push_back("port " + std::to_string(port) + " is held by another process: " + holders.holding());
			return;
		}
		facts.push_back(holders.verdict());
		if(!holders.problem().empty()) problems.push_back(holders.problem());
		if(isRunning()) {
			addStrangers(holders);
		} else {
			adoptHolders(holders);
		}
	}

	void serviceFindings::addFreePort(const portHolders& holders) {
		if(isRunning()) {
			problems.push_back("it runs, but nothing listens on port " + std::to_string(checkedPort));
		} else {
			absences.push_back(holders.verdict());
		}
	}

	void serviceFindings::adoptHolders(const portHolders& holders) {
		Processes found;
		for(const long long pid : holders.visibleHolders()) {
			const std::optional<runningProcess> process = procTable::byPid(pid);
			if(process) found.push_back(*process);
		}
		if(found.empty()) unseenHolder = holders.holding();
		adopt(found);
	}

	void serviceFindings::addStrangers(const portHolders& holders) {
		Strings strangers;
		for(const long long pid : holders.holdersOutside(family)) strangers.push_back(std::to_string(pid));
		if(strangers.empty()) return;
		problems.push_back("port " + std::to_string(checkedPort) + " is held by pid " + text::join(", ", strangers)
			+ ", not by the daemon");
	}

	void serviceFindings::findListening() {
		if(processes.empty()) return;
		for(const auto& [port, holders] : portHolders::everyPort()) {
			bool isOurs = false;
			for(const portHolders::row& row : holders.rows()) {
				if(!shareAPid(row.holders, family)) continue;
				isOurs = true;
				const std::string endpoint = row.endpoint + " (" + row.protocol + ")";
				if(!text::isOneOf(endpoint, endpoints)) endpoints.push_back(endpoint);
			}
			if(isOurs && port != checkedPort && !holders.problem().empty()) problems.push_back(holders.problem());
		}
	}

	// Why the lines of a log cannot be shown; '' when they can.
	std::string logTrouble(const std::string& path) {
		const std::string hidden = hiddenPath::because(path);
		if(!hidden.empty()) return "cannot be read: " + hidden;
		if(!files::exists(path)) return "does not exist";
		if(files::isFolder(path)) return "is a folder";
		if(!files::isFile(path)) return "is no regular file";
		if(!files::isReadable(path)) return "cannot be read: Permission denied";
		return "";
	}

	// The log's last complete lines, read from its end so a large log costs no more than a small one.
	void serviceFindings::readLog(const std::string& path, long long count) {
		const std::string shown = "log " + shownPath::of(path);
		const std::string trouble = logTrouble(path);
		if(!trouble.empty()) {
			problems.push_back(shown + " " + trouble);
			return;
		}
		ftReport::file(path);
		logReader reader(path, "");
		const Strings lines = reader.lastLines(count).lines;
		const std::string heading = shown + ", " + byteSize::exact(reader.size()) + ", last written "
			+ duration::ago(files::modified(path));
		if(lines.empty()) {
			log.push_back(heading + ", empty\n");
			return;
		}
		log.push_back(heading + "; its last " + quantity::of(lines.size(), "line", "lines") + ":\n");
		for(const std::string& line : lines) log.push_back("  " + utf8Text::clipped(line, LOG_LINE_CLIP) + "\n");
	}

	std::string serviceFindings::verdict() const {
		if(!isRunning()) return "not running: " + text::join("; ", absences) + ".";
		const std::string verdict = "running: " + runningText();
		if(problems.empty()) return verdict + ".";
		return verdict + "; " + quantity::of(problems.size(), "problem", "problems") + " noted.";
	}

	// "pid 1234 (up 2h05m), listening on 127.0.0.1:9001 (tcp)"
	std::string serviceFindings::runningText() const {
		if(processes.empty()) return unseenHolder;
		Strings running;
		for(const runningProcess& process : processes) {
			running.push_back("pid " + std::to_string(process.pid)
				+ " (up " + duration::age(wallClock::now() - process.started) + ")");
		}
		std::string ports = "listening on no port";
		if(!endpoints.empty()) ports = "listening on " + text::join(", ", endpoints);
		return text::join(", ", running) + ", " + ports;
	}

	void serviceFindings::print() const {
		ftReport::verdict(verdict());
		for(const std::string& problem : problems) ftReport::note(problem);
		for(const runningProcess& process : processes) {
			const long long age = wallClock::now() - process.started;
			const std::string pid = std::to_string(process.pid);
			ftReport::row("pid " + pid + " up " + duration::age(age) + ": "
				+ utf8Text::clipped(process.command, procTable::CLIP)
				+ childText(process.pid) + "\n", pid + "\t" + std::to_string(age) + "\t" + process.command + "\n");
		}
		for(const std::string& fact : facts) ftReport::label(fact + "\n");
		for(const std::string& line : log) ftReport::label(line);
	}

	std::string serviceFindings::childText(long long pid) const {
		const auto children = std::count_if(family.begin(), family.end(),
			[pid](long long member) { return procTable::parentOf(member) == pid; });
		if(children == 0) return "";
		return " (+" + quantity::of(children, "child process", "child processes") + ")";
	}

	// One daemon's health in one call: is it running and since when, does its pidfile agree, which ports it listens
	// on and whether another process is bound beside it, and the end of its log. Several copies matching
	// at once are called out: an old one left running keeps answering part of the requests.
	class serviceCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::service() {
	return std::make_unique<serviceCommand>();
}

std::string serviceCommand::name() const {
	return "service";
}

std::string serviceCommand::summary() const {
	return "one daemon's health: running since when, pidfile, ports, co-binding, log tail";
}

std::string serviceCommand::helpText() const {
	return "usage: ft service [--pattern <re>] [--port <n>] [--pidfile <path>] [--log <path>] [--lines <n>]\n\n"
		"Finds a daemon by command line, port or pidfile and says in one sentence whether it runs:\n"
		"its pids and ages, whether the pidfile names a running process that is the daemon, the\n"
		"ports its processes listen on, other processes bound to the same port, several copies\n"
		"running at once, and the last lines of its log. Exit 0 running, 2 not running.\n\n"
		+ argParser::optionsHelp(spec());
}

Json serviceCommand::spec() const {
	return Json::object({
		{"tool", "service"},
		{"input", nullptr},
		{"data", "pid, seconds up, command"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--pattern", "ft-conformance-sleeper"})},
				{"needs", "sleeper"}, {"expect", "result"}}),
		})},
		{"description", "One daemon's health, found by pattern, port and/or pidfile: "
			"running pids and ages, whether the pidfile agrees, "
			"listening ports, co-bound or duplicate copies, last log lines. "
			"Opens with \"running: ...\" or \"not running: ...\" (exit 2)."},
		{"params", Json::object({
			{"pattern", Json::object({{"type", "string"}, {"cli", "--pattern"}, {"placeholder", "re"},
				{"description", "PCRE matched against command lines"}})},
			{"port", Json::object({{"type", "integer"}, {"cli", "--port"}, {"placeholder", "n"}, {"terse", true},
				{"description", "The port it should listen on"}})},
			{"pidfile", Json::object({{"type", "string"}, {"cli", "--pidfile"}, {"placeholder", "path"},
				{"path", true}, {"terse", true},
				{"description", "Its pidfile"}})},
			{"log", Json::object({{"type", "string"}, {"cli", "--log"}, {"placeholder", "path"}, {"path", true}, {"terse", true},
				{"description", "Its log"}})},
			{"lines", Json::object({{"type", "integer"}, {"cli", "--lines"}, {"placeholder", "n"},
				{"description", "Log lines to show (default " + std::to_string(DEFAULT_LINES) + ")"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int serviceCommand::run(const Strings& arguments) {
	const flagValues flags = flagsOnly::of(*this, arguments);
	const bool isNamed = flags.has("--pattern") || flags.has("--port") || flags.has("--pidfile");
	if(!isNamed) fail("usage: ft service [flags]: give a --pattern, --port or --pidfile to find it by");
	procTable::requireProc("service");
	serviceFindings findings;
	if(flags.has("--pattern")) findings.findByPattern(flags.text("--pattern"));
	if(flags.has("--pidfile")) findings.checkPidfile(flags.text("--pidfile"), flags.has("--pattern"));
	if(flags.has("--port")) {
		findings.checkPort(positiveNumber::from(flags.text("--port"), "--port", socketTable::HIGHEST_PORT));
	}
	findings.findListening();
	if(flags.has("--log")) {
		long long lines = DEFAULT_LINES;
		if(flags.has("--lines")) lines = positiveNumber::from(flags.text("--lines"), "--lines", MOST_LINES);
		findings.readLog(flags.text("--log"), lines);
	}
	findings.print();
	if(findings.isRunning()) return FT_OK;
	return FT_NO_MATCH;
}
