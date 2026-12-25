#include "argParser.h"
#include "callSession.h"
#include "commandPattern.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "numbers.h"
#include "procTable.h"
#include "processContext.h"
#include "processSubject.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <unistd.h>

namespace {
	// How long a signal sent with no grace is watched for its effect before the outcome is told.
	constexpr double WATCH_SECONDS = 5;
	// The grace of the call that the first line gives to force a process that outlived the watch.
	constexpr int FORCING_GRACE = 3;
	// How long grace=0 looks for an exit after the signal, so a process that ends at once is told as ended; one that
	// takes longer, such as a worker draining on TERM, is never waited for.
	constexpr double GLANCE_SECONDS = 0.2;
	constexpr double MAX_GRACE = 30;
	constexpr long long DEFAULT_MAX = 5;
	const orderedMap<std::string, int> SIGNALS = {{"TERM", SIGTERM}, {"INT", SIGINT}, {"HUP", SIGHUP}, {"QUIT", SIGQUIT},
		{"USR1", SIGUSR1}, {"USR2", SIGUSR2}, {"KILL", SIGKILL}};
	// How long a process gets to exit after KILL, which it can neither catch nor ignore; only one stuck in the
	// kernel outlasts it.
	constexpr double KILL_WAIT = 1;
	constexpr double POLL_SECONDS = 0.05;
	// How many matches a refusal over max names.
	constexpr std::size_t REFUSAL_NAMES = 3;

	// What became of one target.
	struct outcome {
		std::string text;
		bool isGone = false;
		// Why it took a KILL, '' when it did not.
		std::string killedBecause;
		// Sent the signal and perhaps handling it.
		bool isHandling = false;
		// A KILL has yet to be tried on it.
		bool isForcible = false;
	};

	using Outcomes = std::unordered_map<long long, outcome>;

	outcome gone(const std::string& text) {
		return {text, true, "", false, false};
	}

	outcome stillThere(const std::string& text) {
		return {text, false, "", false, false};
	}

	std::string lineOf(const runningProcess& process, const std::string& text) {
		return "pid " + std::to_string(process.pid) + " " + text + ": "
			+ utf8Text::clipped(process.command, procTable::CLIP);
	}

	// Which processes the call named, and which of them it may signal.
	struct selection {
		Processes targets;
		// A line for each process passed over or spared, saying why.
		Strings notes;
		std::size_t spared = 0;
	};

	// The processes named by pid, each once and matching the pattern when there is one, and a note for every pid
	// passed over.
	selection namedProcesses(const Pids& pids, commandPattern pattern) {
		selection named;
		Pids asked;
		for(const long long pid : pids) {
			if(holdsPid(asked, pid)) continue;
			asked.push_back(pid);
			const std::optional<runningProcess> process = procTable::byPid(pid);
			if(!process) {
				named.notes.push_back(processSubject::missing(pid));
			} else if(pattern.matches(process->command)) {
				named.targets.push_back(*process);
			} else {
				named.notes.push_back(lineOf(*process, "left alone, its command line does not match the pattern"));
			}
		}
		if(pattern.hasUnchecked()) named.notes.push_back(pattern.uncheckedWords());
		return named;
	}

	// This ft process always matches its own pattern, so it is passed over without a word. No process is ended while
	// another may match too, but for the callers, which are spared either way.
	selection patternMatches(const std::string& rawPattern) {
		commandPattern pattern(rawPattern);
		commandPattern ofCallers(rawPattern);
		const Pids ownLine = procTable::ownLine();
		selection matching;
		for(const runningProcess& process : procTable::withCommands()) {
			if(process.pid == ::getpid()) continue;
			commandPattern* tried = &pattern;
			if(holdsPid(ownLine, process.pid)) tried = &ofCallers;
			if(tried->matches(process.command)) matching.targets.push_back(process);
		}
		if(pattern.hasUnchecked()) fail("nothing was signaled: " + pattern.uncheckedWords());
		return matching;
	}

	// Why a process must not be signaled, or '' when it may be. Ending an ancestor ends the caller:
	// `cd x && pkill -f server; ./dev.sh` once killed the very shell running it.
	std::string spareReason(long long pid, const Pids& ownLine) {
		if(pid == 1) return "PID 1 (init)";
		if(pid == ::getpid()) return "this ft kill itself";
		if(holdsPid(ownLine, pid)) return "an ancestor of this call";
		return "";
	}

	// '' for a process this call may end, else "other directory (runs in /x)": one that runs outside the caller's
	// base and was not started by this session belongs to someone else.
	std::string outsideScopeReason(long long pid, const std::string& scope, long long rootPid) {
		if(scope.empty()) return "";
		const std::optional<std::string> folder = procTable::folderOf(pid);
		if(folder && files::isAtOrInside(*folder, scope)) return "";
		if(procTable::isBeneath(pid, rootPid)) return "";
		if(!folder) return "other directory (its folder cannot be read)";
		return "other directory (runs in " + *folder + ")";
	}

	// Moves the processes that may not be signaled out of the targets. The scope is the directory a pattern is
	// confined to, '' for none.
	void spare(selection& chosen, const std::string& scope) {
		const Pids ownLine = procTable::ownLine();
		long long rootPid = 0;
		if(!scope.empty()) rootPid = callSession::rootPid();
		bool sparedElsewhere = false;
		Processes targets;
		for(const runningProcess& process : chosen.targets) {
			std::string reason = spareReason(process.pid, ownLine);
			if(reason.empty()) {
				reason = outsideScopeReason(process.pid, scope, rootPid);
				if(!reason.empty()) sparedElsewhere = true;
			}
			if(reason.empty()) {
				targets.push_back(process);
				continue;
			}
			chosen.notes.push_back(lineOf(process, "spared, " + reason));
			chosen.spared++;
		}
		chosen.targets = targets;
		if(sparedElsewhere) {
			chosen.notes.push_back("everywhere=true (--everywhere) also ends the processes spared as another directory's");
		}
	}

	// Nothing once the signal is on its way, else the outcome that stopped it. A process that has exited since it was
	// found, or whose pid now names another process, is not signaled.
	std::optional<outcome> send(const runningProcess& process, const std::string& signal) {
		if(!procTable::stillRuns(process)) return gone("already gone");
		if(::kill(static_cast<pid_t>(process.pid), SIGNALS.get(signal)) == 0) return std::nullopt;
		if(errno == ESRCH) return gone("already gone");
		if(errno == EPERM) return stillThere("permission denied, it runs as " + procTable::ownerOf(process.pid));
		return stillThere(std::string("not signaled: ") + std::strerror(errno));
	}

	struct signaled {
		// How each process the signal could not reach stands.
		Outcomes outcomes;
		// The seconds each that exited took, by pid.
		std::vector<std::pair<long long, double>> exited;
		Processes running;
	};

	// Signals each process and waits up to this many seconds for all of them to exit.
	signaled signalAndWait(const Processes& processes, const std::string& signal, double seconds) {
		signaled sent;
		for(const runningProcess& process : processes) {
			const std::optional<outcome> failure = send(process, signal);
			if(failure) {
				sent.outcomes[process.pid] = *failure;
			} else {
				sent.running.push_back(process);
			}
		}
		const double started = wallClock::preciseNow();
		while(true) {
			std::erase_if(sent.running, [&](const runningProcess& process) {
				if(procTable::stillRuns(process)) return false;
				sent.exited.emplace_back(process.pid, wallClock::preciseNow() - started);
				return true;
			});
			if(sent.running.empty() || wallClock::preciseNow() - started >= seconds) return sent;
			wallClock::sleep(POLL_SECONDS);
		}
	}

	outcome stuck(const runningProcess& process) {
		std::string state = "?";
		const std::optional<runningProcess> now = procTable::withoutCommand(process.pid);
		if(now) state = now->state;
		if(state == "D") return stillThere("still running after KILL: state D, stuck waiting on the kernel");
		return stillThere("still running after KILL, state " + state);
	}

	// The outcomes of a wait with "ended by TERM after 0.4s" for each process that exited.
	Outcomes withEnded(const signaled& sent, const std::string& signal) {
		Outcomes outcomes = sent.outcomes;
		for(const auto& [pid, seconds] : sent.exited) {
			outcomes[pid] = gone("ended by " + signal + " after " + duration::measured(seconds));
		}
		return outcomes;
	}

	// Sends the signal, gives the targets the grace to exit, then KILLs the survivors.
	Outcomes endWithin(double grace, const Processes& targets, const std::string& signal) {
		const signaled first = signalAndWait(targets, signal, grace);
		Outcomes outcomes = withEnded(first, signal);
		Processes survivors = first.running;
		if(signal != "KILL") {
			const signaled second = signalAndWait(survivors, "KILL", KILL_WAIT);
			for(const auto& [pid, unreached] : second.outcomes) outcomes[pid] = unreached;
			const std::string shownGrace = numbers::shown(grace) + "s";
			outcome neededKill = gone("needed KILL, still running " + shownGrace + " after " + signal);
			neededKill.killedBecause = signal + " was not enough in " + shownGrace;
			for(const auto& [pid, seconds] : second.exited) outcomes[pid] = neededKill;
			survivors = second.running;
		}
		for(const runningProcess& process : survivors) outcomes[process.pid] = stuck(process);
		return outcomes;
	}

	// A signal with no grace is all the caller asked for: it is sent, the targets are watched, and one still running
	// is reported, never sent a stronger signal than asked.
	Outcomes signalOnly(const Processes& targets, const std::string& signal) {
		const signaled sent = signalAndWait(targets, signal, WATCH_SECONDS);
		Outcomes outcomes = withEnded(sent, signal);
		for(const runningProcess& process : sent.running) {
			if(signal == "KILL") {
				outcomes[process.pid] = stuck(process);
				continue;
			}
			outcome outlived = stillThere("still running after " + numbers::shown(WATCH_SECONDS)
				+ "s, not killed; grace=N escalates to KILL");
			outlived.isForcible = true;
			outcomes[process.pid] = outlived;
		}
		return outcomes;
	}

	// grace=0 asks for the signal alone: it is sent, each target is glanced at, and none is ever sent KILL, since
	// one still running may be handling the signal.
	Outcomes sendOnly(const Processes& targets, const std::string& signal) {
		const signaled sent = signalAndWait(targets, signal, GLANCE_SECONDS);
		Outcomes outcomes = sent.outcomes;
		for(const auto& [pid, seconds] : sent.exited) outcomes[pid] = gone("sent " + signal + "; ended");
		for(const runningProcess& process : sent.running) {
			if(signal == "KILL") {
				outcomes[process.pid] = stuck(process);
				continue;
			}
			outcome handling = stillThere("sent " + signal + "; still running (it may be handling the signal"
				+ toolMentions::advice("; ft_wait pid=" + std::to_string(process.pid) + " waits for it to end") + ")");
			handling.isHandling = true;
			outcomes[process.pid] = handling;
		}
		return outcomes;
	}

	struct tally {
		std::size_t ended = 0;
		std::size_t killed = 0;
		std::string killedBecause;
		std::size_t running = 0;
		std::size_t handling = 0;
		Strings forcible;
	};

	tally tallied(const Processes& targets, const Outcomes& outcomes) {
		tally counts;
		for(const runningProcess& process : targets) {
			const outcome& outcome = outcomes.at(process.pid);
			if(!outcome.killedBecause.empty()) {
				counts.killed++;
				counts.killedBecause = outcome.killedBecause;
			}
			if(outcome.isHandling) counts.handling++;
			if(outcome.isForcible) counts.forcible.push_back(std::to_string(process.pid));
			if(outcome.isGone) {
				counts.ended++;
			} else {
				counts.running++;
			}
		}
		return counts;
	}

	// ", not killed; ft_kill pids=[12,15] grace=3 forces them" for the targets that outlived a signal sent alone, ''
	// when there are none.
	std::string forcingWords(const Strings& pids) {
		if(pids.empty()) return "";
		std::string object = "it";
		if(pids.size() > 1) object = "them";
		return ", not killed" + toolMentions::advice("; ft_kill pids=[" + text::join(",", pids) + "] grace="
			+ std::to_string(FORCING_GRACE) + " forces " + object);
	}

	// How long each target has run and where, read before any signal, since a process that has ended no longer has
	// a folder to read.
	std::unordered_map<long long, std::string> contextsOf(const Processes& targets) {
		std::unordered_map<long long, std::string> contexts;
		for(const runningProcess& process : targets) contexts[process.pid] = processContext::of(process.pid, process.started);
		return contexts;
	}

	// One signaling of the processes selected, and the words that tell of it.
	class ending {
	public:
		explicit ending(const selection& chosen) : chosen(chosen), contexts(contextsOf(chosen.targets)) {}

		int reportDry(const std::string& signal) const {
			std::string summary = "dry run: would end " + procTable::counted(chosen.targets.size());
			if(chosen.spared > 0) summary += ", spare " + std::to_string(chosen.spared);
			ftReport::verdict(summary + "; nothing was signaled");
			for(const runningProcess& process : chosen.targets) printTarget(process, "would be sent " + signal);
			printNotes();
			return FT_OK;
		}

		// A count, then one line per target with its outcome, then the notes. Exit 1 while any target still runs, since
		// the caller asked for it to be gone; the count then gives the call that forces it. A KILL that ended a process
		// is named on the first line: a process killed that way had no chance to finish its work, so only an end by the
		// requested signal needs no check.
		int report(const Outcomes& outcomes) const {
			const tally counts = tallied(chosen.targets, outcomes);
			std::string summary = "ended " + procTable::counted(counts.ended);
			if(counts.killed > 0) {
				summary += ", " + std::to_string(counts.killed) + " of them by KILL after " + counts.killedBecause;
			}
			summary += sparedWords();
			if(counts.running > 0) {
				summary += "; " + std::to_string(counts.running) + " still running" + forcingWords(counts.forcible);
			}
			if(counts.running == 0 && counts.killed == 0) summary += "; gone, no need to check";
			ftReport::verdict(summary);
			printOutcomes(outcomes);
			if(counts.running > 0) return FT_ERROR;
			return FT_OK;
		}

		// grace=0: the signal alone was asked for, so a target still running is no failure; exit 1 only for one the
		// signal could not reach.
		int reportSent(const Outcomes& outcomes) const {
			const tally counts = tallied(chosen.targets, outcomes);
			const std::size_t unreached = counts.running - counts.handling;
			std::string summary = "signaled " + procTable::counted(chosen.targets.size())
				+ " without waiting (grace=0, no KILL after it): " + std::to_string(counts.ended) + " ended, "
				+ std::to_string(counts.handling) + " still running";
			if(unreached > 0) summary += ", " + std::to_string(unreached) + " not signaled";
			ftReport::verdict(summary + sparedWords());
			printOutcomes(outcomes);
			if(unreached > 0) return FT_ERROR;
			return FT_OK;
		}

	private:
		const selection& chosen;
		std::unordered_map<long long, std::string> contexts;

		std::string sparedWords() const {
			if(chosen.spared == 0) return "";
			return "; spared " + std::to_string(chosen.spared);
		}

		void printOutcomes(const Outcomes& outcomes) const {
			for(const runningProcess& process : chosen.targets) printTarget(process, outcomes.at(process.pid).text);
			printNotes();
		}

		// A pipe step reads pid TAB outcome.
		void printTarget(const runningProcess& process, const std::string& happened) const {
			ftReport::row(lineOf(process, happened) + " (" + contexts.at(process.pid) + ")\n",
				std::to_string(process.pid) + "\t" + happened + "\n");
		}

		void printNotes() const {
			for(const std::string& note : chosen.notes) ftReport::note(note);
		}
	};

	// The processes passed over and spared are what the sentence names, since nothing else was found.
	int reportNothing(const Strings& notes, const std::string& rawPattern, bool namedPids) {
		std::string closing = "nothing to end";
		if(!namedPids) closing = processSubject::noneMatch(rawPattern);
		if(!namedPids && !notes.empty()) closing += " apart from the spared ones";
		if(!notes.empty()) closing += ": " + text::join("; ", notes);
		return ftReport::noResult(closing);
	}

	// TERM, term or SIGTERM as TERM; any other name is refused with the list.
	std::string signalNamed(const std::string& name) {
		std::string signal = text::upper(name);
		if(text::startsWith(signal, "SIG")) signal = signal.substr(3);
		if(!SIGNALS.has(signal)) fail("--signal takes " + text::join(", ", SIGNALS.keys()) + ", not " + name);
		return signal;
	}

	// The caller's base with its symlinks followed, as the kernel names the folder a process runs in; '' for none.
	std::string callerScope() {
		if(shownPath::base().empty()) return "";
		return files::resolved(shownPath::base()).value_or(shownPath::base());
	}

	// Nothing when the call gave none: no KILL is ever sent then.
	std::optional<double> graceFrom(const flagValues& flags) {
		if(!flags.has("--grace")) return std::nullopt;
		return givenSeconds::from(flags.text("--grace"), "--grace", 0, MAX_GRACE);
	}

	void requireWithinMax(const Processes& targets, long long most, const std::string& rawPattern) {
		const std::size_t count = targets.size();
		if(static_cast<long long>(count) <= most) return;
		fail("pattern '" + rawPattern + "' matches " + std::to_string(count)
			+ " processes, more than max " + std::to_string(most)
			+ ", so nothing was signaled: " + procTable::named(targets, REFUSAL_NAMES) + ". Narrow the pattern or raise max.");
	}

	class killCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::kill() {
	return std::make_unique<killCommand>();
}

std::string killCommand::name() const {
	return "kill";
}

std::string killCommand::summary() const {
	return "end processes safely: a signal, KILL only after a grace asked for; never ft or its callers";
}

std::string killCommand::helpText() const {
	return "usage: ft kill [--pattern <re>] [--signal <name>] [--grace <seconds>] [--max <n>] [--dry] [pid...]\n\n"
		"Ends the processes whose command line matches the pattern, or the pids named; with both,\n"
		"a pid must also match. It sends TERM, or the --signal named, and watches for "
			+ numbers::shown(WATCH_SECONDS) + "s; like the\n"
		"shell's kill it sends no KILL on its own. --grace gives each process that long to exit, then\n"
		"sends KILL to the survivors. --grace 0 sends the signal and does not wait, and says whether each\n"
		"process still runs at that moment. It prints one line per process saying what happened.\n"
		"It never signals itself, its ancestors (the shell, the MCP server, the Claude session) or PID 1:\n"
		"a match among them is listed as spared. Exit 0 when every target is gone (with --grace 0, when\n"
		"every target was signaled), 2 when nothing matched, 1 when one still runs.\n"
		"On the command line a pattern reaches every process you may signal. Only a call with a base, as\n"
		"ft_kill makes, spares the processes that neither run in that folder nor were started by this\n"
		"session, and --everywhere ends those too.\n\n"
		+ argParser::optionsHelp(spec());
}

Json killCommand::spec() const {
	return Json::object({
		{"tool", "kill"},
		{"base", false},
		{"input", nullptr},
		{"primaryList", "pids"},
		{"data", "pid, outcome"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{pid}"})}, {"needs", "sleeper"}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--pattern", "no-such-process-[x]yz"})}, {"expect", "noResult"}}),
		})},
		{"description", "End processes (kill, pkill -f): pids=[...] or pattern. "
			"Sends TERM or signal alone; only grace adds KILL. Never "
			"signals itself, its callers or PID 1; a pattern ends only processes in base or started by this session unless "
			"everywhere=true."},
		{"params", Json::object({
			{"pattern", Json::object({{"type", "string"}, {"cli", "--pattern"}, {"placeholder", "re"},
				{"description", "PCRE on full command lines"}})},
			{"pids", Json::object({{"type", "array"}, {"cli", "positional"}, {"items", Json::object({{"type", "integer"}})},
				{"description", "Pids; with pattern, matching ones only"}})},
			{"signal", Json::object({{"type", "string"}, {"cli", "--signal"}, {"placeholder", "name"},
				{"description", "TERM (default), INT, HUP, QUIT, USR1, USR2 or KILL"}})},
			{"grace", Json::object({{"type", "number"}, {"cli", "--grace"}, {"placeholder", "seconds"},
				{"description", "Seconds before KILL, never sent without it; 0 does not wait"}})},
			{"max", Json::object({{"type", "integer"}, {"cli", "--max"}, {"placeholder", "n"},
				{"description", "Most a pattern may end (default " + std::to_string(DEFAULT_MAX) + ")"}})},
			{"dry", Json::object({{"type", "boolean"}, {"cli", "--dry"}, {"terse", true},
				{"description", "List only, signal nothing"}})},
			{"everywhere", Json::object({{"type", "boolean"}, {"cli", "--everywhere"},
				{"description", "Pattern also ends matches outside base"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int killCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	procTable::requireProc("kill");
	Pids pids;
	for(const std::string& given : parsed.positional) {
		pids.push_back(positiveNumber::from(given, "a pid", procTable::HIGHEST_PID));
	}
	if(!flags.has("--pattern") && pids.empty()) fail("usage: ft kill [flags] [pid...]: give a --pattern, pids, or both");
	const std::string rawPattern = flags.text("--pattern");
	commandPattern pattern;
	if(flags.has("--pattern")) pattern = commandPattern(rawPattern);
	const std::string signal = signalNamed(flags.text("--signal", "TERM"));
	const std::optional<double> grace = graceFrom(flags);
	selection chosen;
	if(pids.empty()) {
		chosen = patternMatches(rawPattern);
	} else {
		chosen = namedProcesses(pids, pattern);
	}
	// Another session's server matches `php -S` as well as this one's does, so a pattern stays in the caller's base.
	std::string scope;
	if(pids.empty() && !flags.has("--everywhere")) scope = callerScope();
	spare(chosen, scope);
	if(chosen.targets.empty()) return reportNothing(chosen.notes, rawPattern, !pids.empty());
	const long long most = std::max(1LL, flags.integer("--max", DEFAULT_MAX));
	if(pattern.isGiven()) requireWithinMax(chosen.targets, most, rawPattern);
	const ending ending(chosen);
	if(flags.has("--dry")) return ending.reportDry(signal);
	if(!grace) return ending.report(signalOnly(chosen.targets, signal));
	if(*grace == 0) return ending.reportSent(sendOnly(chosen.targets, signal));
	return ending.report(endWithin(*grace, chosen.targets, signal));
}
