#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "ftReport.h"
#include "givenPath.h"
#include "openFilesReports.h"
#include "processReports.h"
#include "processRows.h"
#include "processSubject.h"

#include <algorithm>

namespace {
	constexpr long long DEFAULT_CLIP = 160;
	// A narrowed listing is short, so its command lines are shown longer: the arguments a pattern was for are usually
	// past the default clip.
	constexpr long long NARROWED_CLIP = 400;
	constexpr long long DEFAULT_LIMIT = 40;
	const std::string PATHS_USAGE = "usage: ft ps --holding [--recursive] <path...>, or ft ps --deleted [path...]";

	Strings existingPaths(const Strings& given) {
		Strings paths;
		for(const std::string& path : given) paths.push_back(givenPath::existing(path));
		return paths;
	}

	// holding names exactly its paths; with recursive, everything under them as well.
	pathScope holdingScope(const parsedArguments& parsed) {
		const Strings paths = existingPaths(parsed.positional);
		if(paths.empty()) fail(PATHS_USAGE);
		if(parsed.flags.has("--recursive")) return pathScope::under(paths);
		return pathScope::exactly(paths);
	}

	// What each flag cannot be asked for with, as either would go unanswered.
	const orderedMap<std::string, Strings> APART = {{"--mine", {"--pid", "--holding", "--deleted"}},
		{"--tree", {"--holding", "--deleted"}}, {"--detail", {"--tree", "--holding", "--deleted"}}};

	void refuseMixedReports(const flagValues& flags) {
		for(const auto& [flag, others] : APART) {
			if(!flags.has(flag)) continue;
			for(const std::string& other : others) {
				if(flags.has(other)) fail("ft ps takes " + flag + " or " + other + ", not both; make a call for each");
			}
		}
		const bool isAboutFiles = flags.has("--holding") || flags.has("--deleted");
		if(flags.has("--recursive") && !isAboutFiles) fail("--recursive belongs with --holding");
	}

	Pids matchingPids(commandPattern& pattern) {
		Pids pids;
		for(const runningProcess& process : procTable::withCommands()) {
			if(!pattern.matchedBy(process.pid, process.command).empty()) pids.push_back(process.pid);
		}
		return pids;
	}

	askedHolders holdersFrom(const flagValues& flags, commandPattern& pattern) {
		askedHolders asked;
		if(flags.has("--pid")) {
			asked.pid = processSubject::askedPid(flags);
			asked.words = " with pid " + std::to_string(*asked.pid);
		}
		if(flags.has("--pattern")) {
			pattern = commandPattern(flags.text("--pattern"));
			asked.matching = matchingPids(pattern);
			asked.words += " matching " + flags.text("--pattern");
			if(pattern.hasUnchecked()) asked.words += " (" + pattern.uncheckedWords() + ")";
		}
		return asked;
	}

	int printOpenFiles(const parsedArguments& parsed) {
		commandPattern pattern;
		const askedHolders asked = holdersFrom(parsed.flags, pattern);
		int exitCode = FT_OK;
		if(parsed.flags.has("--deleted")) {
			exitCode = deletedFilesReport::print(pathScope::under(existingPaths(parsed.positional)), asked);
		} else {
			exitCode = fileHoldersReport::print(holdingScope(parsed), asked);
		}
		if(exitCode == FT_OK) pattern.noteUnchecked();
		return exitCode;
	}

	processView viewFrom(const flagValues& flags) {
		processView view;
		long long usualClip = DEFAULT_CLIP;
		if(flags.has("--pattern") || flags.has("--pid")) usualClip = NARROWED_CLIP;
		if(flags.has("--pattern")) view.pattern = commandPattern(flags.text("--pattern"));
		view.clip = static_cast<std::size_t>(std::max(0LL, flags.integer("--clip", usualClip)));
		view.limit = static_cast<std::size_t>(std::max(1LL, flags.integer("--limit", DEFAULT_LIMIT)));
		view.isDetailed = flags.has("--detail");
		return view;
	}

	int printTree(const flagValues& flags, processView& view) {
		if(flags.has("--pid")) return processTreeReport::ofPid(processSubject::askedPid(flags), view);
		return processTreeReport::ofSession(view);
	}

	// Every process the pattern matches, less this call's own line.
	ListedProcesses matchingPattern(commandPattern& pattern) {
		ListedProcesses found;
		commandPattern any;
		for(const runningProcess& process : procTable::matchingOthers(any)) {
			const std::string matched = pattern.matchedBy(process.pid, process.command);
			if(!pattern.isGiven() || !matched.empty()) found.push_back({process, matched});
		}
		return found;
	}

	// The one process pid names, when it also matches the pattern.
	ListedProcesses withPid(long long pid, commandPattern& pattern) {
		const std::optional<runningProcess> process = procTable::byPid(pid);
		if(!process) return {};
		const std::string matched = pattern.matchedBy(pid, process->command);
		if(pattern.isGiven() && matched.empty()) return {};
		return {{*process, matched}};
	}

	// "no process matches pl.php", "no process with pid 123".
	std::string nothingListed(const flagValues& flags) {
		if(flags.has("--pid")) {
			const std::string sentence = processSubject::missing(processSubject::askedPid(flags));
			if(!flags.has("--pattern")) return sentence;
			return sentence + " matching " + flags.text("--pattern");
		}
		if(flags.has("--pattern")) return "no process matches " + flags.text("--pattern");
		return "no process to list beside this call and its callers";
	}

	class psCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::ps() {
	return std::make_unique<psCommand>();
}

std::string psCommand::name() const {
	return "ps";
}

std::string psCommand::summary() const {
	return "list running processes with how long each has run";
}

std::string psCommand::helpText() const {
	return "usage: ft ps [--pattern <re>] [--clip <n>] [--limit <n>] [--detail] [--pid <n>] [--tree] [--mine]\n"
		"       ft ps --holding [--recursive] <path...>   or   ft ps --deleted [path...]\n\n"
		"Lists running processes, oldest first: pid, parent, state, how long it has run,\n"
		"CPU time, memory, when it started and its command line; --detail adds its working\n"
		"directory, threads, children, open files and the TCP and UDP sockets it listens on,\n"
		"from the kernel's tables, so a port its command line names is not taken for one it\n"
		"holds (or \"listens on nothing\"). Reads /proc, so it works where ps and\n"
		"pgrep are not installed, and leaves out itself and the processes that started it.\n"
		"--tree prints the tree under --pid (default: this session's top process, the nearest\n"
		"Claude Code ancestor), indented, with ages. --mine lists what this session started that\n"
		"still runs and flags orphans (parent now PID 1) tied to the session's folder.\n"
		"--holding scans /proc/<pid>/fd of every other process for the paths, where lsof and fuser are\n"
		"not installed: pid, fd, mode (r, w, rw, append; cwd for a working directory), command and the\n"
		"/proc/locks entries on them. --deleted lists deleted files still held open with the disk space\n"
		"they keep. --pid and --pattern pick the holders of either. Processes of other users and\n"
		"protected ones are hidden unless ft runs as root, and counted. --mine, --holding and --deleted\n"
		"are reports of their own: --mine takes no --pid, and neither of the others goes with --tree or\n"
		"--detail.\n\n"
		+ argParser::optionsHelp(spec());
}

Json psCommand::spec() const {
	return Json::object({
		{"tool", "ps"},
		{"input", nullptr},
		{"data", "pid, parent, state, age seconds, CPU seconds, resident bytes, start ISO, command; "
			"with holding: pid, path, mode, fd; "
			"with deleted: path, bytes, pid"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--pid", "{pid}"})}, {"needs", "sleeper"}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--holding", "{dir}/notes.txt"})}, {"expect", "noResult"}}),
		})},
		{"description", "Processes (ps, pgrep -af, lsof, fuser): "
			"pid, parent, age, CPU, memory, command; same-command processes fold into "
			"one row. holding=[\"f\"]: who has f open; deleted=true: deleted files still held open, with their space."},
		{"params", Json::object({
			{"pattern", Json::object({{"type", "string"}, {"cli", "--pattern"}, {"placeholder", "re"},
				{"description", "PCRE on command line or cwd"}})},
			{"clip", Json::object({{"type", "integer"}, {"cli", "--clip"}, {"placeholder", "n"},
				{"description", "Command bytes shown (" + std::to_string(DEFAULT_CLIP) + "; 0: all)"}})},
			{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"},
				{"description", "Most processes (" + std::to_string(DEFAULT_LIMIT) + ")"}})},
			{"detail", Json::object({{"type", "boolean"}, {"cli", "--detail"},
				{"description", "Add cwd, threads, children, open files, listening sockets"}})},
			{"pid", Json::object({{"type", "integer"}, {"cli", "--pid"}, {"placeholder", "n"},
				{"description", "One process; with tree, its root"}})},
			{"tree", Json::object({{"type", "boolean"}, {"cli", "--tree"}, {"terse", true},
				{"description", "The tree under pid"}})},
			{"mine", Json::object({{"type", "boolean"}, {"cli", "--mine"}, {"description", "This session's processes"}})},
			{"holding", Json::object({{"type", "array"}, {"cli", "positional"}, {"flag", "--holding"}, {"path", true},
				{"placeholder", "path"}, {"terse", true}, {"description", "Paths to find the holders of"}})},
			{"recursive", Json::object({{"type", "boolean"}, {"cli", "--recursive"}, {"aliases", Json::list({"-r"})},
				{"description", "holding: anything under a folder"}})},
			{"deleted", Json::object({{"type", "boolean"}, {"cli", "--deleted"}, {"terse", true},
				{"description", "Deleted files still open; under holding if given"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int psCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	procTable::requireProc("ps");
	refuseMixedReports(flags);
	if(flags.has("--deleted") || flags.has("--holding")) return printOpenFiles(parsed);
	if(!parsed.positional.empty()) fail(PATHS_USAGE);
	processView view = viewFrom(flags);
	if(flags.has("--tree")) return printTree(flags, view);
	if(flags.has("--mine")) return sessionProcessesReport::print(view);
	ListedProcesses processes;
	if(flags.has("--pid")) {
		processes = withPid(processSubject::askedPid(flags), view.pattern);
	} else {
		processes = matchingPattern(view.pattern);
	}
	if(processes.empty()) return ftReport::noResult(nothingListed(flags) + view.pattern.uncheckedClause());
	std::string verdict = procTable::counted(processes.size());
	if(flags.has("--pattern")) {
		verdict += " matching " + flags.text("--pattern") + processRows::matchedWhereWords(processes);
	}
	ftReport::verdict(verdict);
	processRows::print(processes, view);
	view.pattern.noteUnchecked();
	return FT_OK;
}
