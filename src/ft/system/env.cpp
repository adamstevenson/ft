#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "flagsOnly.h"
#include "ftReport.h"
#include "patternLimit.h"
#include "processEnvironment.h"
#include "processSubject.h"
#include "regex.h"
#include "regexTools.h"
#include "secretMask.h"
#include "shownPath.h"
#include "wording.h"

#include <set>

namespace {
	using Variables = processEnvironment::Variables;

	// A listing this long gets compared with another by eye, and names slip; the note names compare=.
	constexpr std::size_t LONGEST_READ_BY_EYE = 12;

	Variables environmentOf(long long pid) {
		const std::optional<Variables> variables = processEnvironment::of(pid);
		if(variables) return *variables;
		const std::string reason = files::lastProblem();
		fail("cannot read the environment of pid " + std::to_string(pid) + ": " + reason + "; "
			+ procTable::unreadableReason(pid));
	}

	// The variables the call asks for by name.
	class nameFilter {
	public:
		explicit nameFilter(const flagValues& flags) {
			if(flags.has("--pattern")) pattern = regexTools::delimit(flags.text("--pattern"));
		}

		bool isGiven() const { return !pattern.empty(); }

		Variables kept(Variables variables) {
			if(isGiven()) std::erase_if(variables, [&](const auto& variable) { return !matches(variable.first); });
			return variables;
		}

		// What is said of the names PCRE gave up on, as the end of a sentence; '' for none.
		std::string uncheckedClause() const {
			return patternLimit::clause(static_cast<long long>(unchecked.size()), "variable name", "variable names");
		}

	private:
		// Delimited, '' for every name.
		std::string pattern;
		std::set<std::string> unchecked;

		bool matches(const std::string& name) {
			if(regex::matches(pattern, name)) return true;
			if(regex::lastFailed()) unchecked.insert(name);
			return false;
		}
	};

	// "  (tree/var/spool here)" for a value that is an absolute path inside the folder paths are shown from, so it
	// reads in the same form as every other path ft shows; '' for any other value. The raw value stays first.
	std::string hereWords(const std::string& value) {
		if(!text::startsWith(value, "/") || text::contains(value, ":")) return "";
		const std::string here = shownPath::of(value);
		if(here == "." || text::startsWith(here, "/")) return "";
		return "  (" + here + " here)";
	}

	// On one line, so that no part of a value can look like a variable of its own.
	std::string shownRow(const std::string& words) {
		return shownPath::onOneLine(words) + "\n";
	}

	// Its fields between tabs, each with a tab of its own written \t.
	std::string dataRow(const Strings& fields) {
		Strings cells;
		for(const std::string& field : fields) cells.push_back(text::replace("\t", "\\t", shownPath::onOneLine(field)));
		return text::join("\t", cells) + "\n";
	}

	int printListing(const std::string& described, const Variables& all, nameFilter& names) {
		if(all.empty()) return ftReport::noResult(described + " has an empty environment");
		const Variables variables = names.kept(all);
		if(variables.empty()) {
			return ftReport::noResult("no variable of " + described + " matches the pattern" + names.uncheckedClause());
		}
		const std::size_t total = all.size();
		std::string count = quantity::of(total, "variable", "variables");
		if(names.isGiven()) {
			count = std::to_string(variables.size()) + " of " + std::to_string(total) + " variables match the pattern";
		}
		ftReport::verdict("environment of " + described + ": " + count + ", "
			+ std::to_string(processEnvironment::secretsIn(variables)) + " masked" + names.uncheckedClause());
		for(const auto& [name, value] : variables) {
			const std::string shown = secretMask::shown(name, value);
			ftReport::row(shownRow(name + "=" + shown + hereWords(shown)), dataRow({name, shown}));
		}
		if(variables.size() >= LONGEST_READ_BY_EYE) {
			ftReport::note("to set this beside another process's environment, compare=<pid> prints only the variables that"
				" differ in value or that one of the two lacks; differences picked from two listings by eye are how names"
				" get missed");
		}
		return FT_OK;
	}

	struct difference {
		std::string shown;
		std::string record;
	};

	struct comparison {
		int added = 0;
		int removed = 0;
		int changed = 0;
		int same = 0;
		std::vector<difference> differences;
	};

	difference oneSided(const std::string& kind, const std::string& sign,
		const std::string& name, const std::string& value) {
		const std::string shown = secretMask::shown(name, value);
		return {shownRow(sign + " " + name + "=" + shown), dataRow({kind, name, shown})};
	}

	// "~ NAME=old → new". A value either side would mask is masked on both.
	difference changed(const std::string& name, const std::string& mine, const std::string& theirs) {
		std::string before = secretMask::shown(name, mine);
		std::string after = secretMask::shown(name, theirs);
		if(secretMask::hides(name, mine) || secretMask::hides(name, theirs)) {
			before = secretMask::masked(mine);
			after = secretMask::masked(theirs);
		}
		return {shownRow("~ " + name + "=" + before + " → " + after), dataRow({"changed", name, before, after})};
	}

	comparison compared(const Variables& mine, const Variables& theirs) {
		comparison compared;
		std::set<std::string> names;
		for(const auto& [name, value] : mine) names.insert(name);
		for(const auto& [name, value] : theirs) names.insert(name);
		for(const std::string& name : names) {
			const auto own = mine.find(name);
			const auto other = theirs.find(name);
			if(other == theirs.end()) {
				compared.removed++;
				compared.differences.push_back(oneSided("removed", "-", name, own->second));
			} else if(own == mine.end()) {
				compared.added++;
				compared.differences.push_back(oneSided("added", "+", name, other->second));
			} else if(own->second == other->second) {
				compared.same++;
			} else {
				compared.changed++;
				compared.differences.push_back(changed(name, own->second, other->second));
			}
		}
		return compared;
	}

	// Two environments without a difference; with a pattern, only as far as it goes.
	std::string sameText(const std::string& one, const std::string& other, long long compared, bool hasPattern) {
		const std::string count = quantity::of(compared, "variable", "variables");
		if(!hasPattern) return one + " and " + other + " have the same environment (" + count + ")";
		if(compared == 0) return "no variable of " + one + " or " + other + " matches the pattern";
		return one + " and " + other + " differ in no variable that matches the pattern (" + count + " compared)";
	}

	int printComparison(const std::string& described, const Variables& all, long long otherPid, nameFilter& names) {
		const std::optional<runningProcess> other = procTable::byPid(otherPid);
		if(!other) return processSubject::reportMissing(otherPid);
		const comparison found = compared(names.kept(all), names.kept(environmentOf(otherPid)));
		const std::string otherName = processSubject::of(*other);
		if(found.differences.empty()) {
			return ftReport::noResult(sameText(described, otherName, found.same, names.isGiven())
				+ names.uncheckedClause());
		}
		ftReport::verdict(described + " → " + otherName + ": " + std::to_string(found.added) + " added, "
			+ std::to_string(found.removed)
			+ " removed, " + std::to_string(found.changed) + " changed, " + std::to_string(found.same) + " the same"
			+ names.uncheckedClause());
		for(const difference& difference : found.differences) ftReport::row(difference.shown, difference.record);
		return FT_OK;
	}

	// A process's environment with its secrets masked, or how two processes' environments differ: the question
	// behind "works in my shell but not in the server".
	class envCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::env() {
	return std::make_unique<envCommand>();
}

std::string envCommand::name() const {
	return "env";
}

std::string envCommand::summary() const {
	return "a process's environment with secret values masked, or the difference between two";
}

std::string envCommand::helpText() const {
	return "usage: ft env [--pid <n>] [--pattern <re>] [--compare <pid>]\n\n"
		"Prints the environment of a process (default: this session's top process) from\n"
		"/proc/<pid>/environ, sorted by name. Values whose name holds KEY, TOKEN, SECRET, PASS, PWD\n"
		"(but not PWD and OLDPWD themselves), AUTH, COOKIE, CREDENTIAL or PRIVATE, and values shaped\n"
		"like tokens, JWTs, URLs with a password or settings that hold one (Password=...;), are masked\n"
		"to their length and kind (a known key format, a placeholder such as changeme, a reference such\n"
		"as ${VAULT:path}). --compare prints only what differs from another process.\n\n"
		+ argParser::optionsHelp(spec());
}

Json envCommand::spec() const {
	return Json::object({
		{"tool", "env"},
		{"base", false},
		{"input", nullptr},
		{"data", "name, value (masked when secret); "
			"with compare: change (added, removed, changed), name, value, new value of a changed one"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--pid", "{pid}", "--pattern", "^PATH$"})},
				{"needs", "sleeper"}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"--pid", "{pid}", "--pattern", "^NO_SUCH_VARIABLE$"})}, {"needs", "sleeper"},
				{"expect", "noResult"}}),
		})},
		{"description", "A process's environment (printenv, /proc/<pid>/environ), sorted, "
			"with secret values masked to their length and "
			"kind. pattern filters names; compare=<pid> prints only the differences. Default: this session's top process."},
		{"params", Json::object({
			{"pid", Json::object({{"type", "integer"}, {"cli", "--pid"}, {"placeholder", "n"},
				{"description", "The process (default: this session's top process)"}})},
			{"pattern", Json::object({{"type", "string"}, {"cli", "--pattern"}, {"placeholder", "re"},
				{"description", "PCRE the variable names must match"}})},
			{"compare", Json::object({{"type", "integer"}, {"cli", "--compare"}, {"placeholder", "pid"},
				{"description", "Another process: print only the differences"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int envCommand::run(const Strings& arguments) {
	const flagValues flags = flagsOnly::of(*this, arguments);
	procTable::requireProc("env");
	const std::optional<runningProcess> process = processSubject::chosen(flags);
	if(!process) return processSubject::reportMissing(processSubject::askedPid(flags));
	nameFilter names(flags);
	const Variables all = environmentOf(process->pid);
	const std::string described = processSubject::named(*process, flags);
	if(!flags.has("--compare")) return printListing(described, all, names);
	const long long otherPid = positiveNumber::from(flags.text("--compare"), "--compare", procTable::HIGHEST_PID);
	return printComparison(described, all, otherPid, names);
}
