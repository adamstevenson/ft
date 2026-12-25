#include "argParser.h"
#include "commands.h"
#include "distinctPlaces.h"
#include "fail.h"
#include "fileAttributes.h"
#include "files.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "givenFiles.h"
#include "modeWords.h"
#include "newFileMode.h"
#include "pathGlob.h"
#include "pathKind.h"
#include "regex.h"
#include "shownPath.h"
#include "treeWalk.h"
#include "unreadableFolder.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t SHOWN_CHANGES = 20;
	const std::string OCTAL = "~^0?[0-7]{1,4}$~D";
	// A longer octal mode, as 00755, names setuid and setgid too.
	constexpr std::size_t MODE_DIGITS = 4;
	constexpr mode_t KEPT_BY_FOLDERS = 06000;
	const std::string CLAUSE = "~^[ugoa]*(?:[-+=][rwxXst]*)+$~D";
	const std::string ACTION = "~([-+=])([rwxXst]*)~";

	mode_t whoBit(char who) {
		if(who == 'u') return 04700;
		if(who == 'g') return 02070;
		if(who == 'o') return 01007;
		return pathKind::MODE_BITS;
	}

	mode_t rightBit(char right) {
		if(right == 'r') return 0444;
		if(right == 'w') return 0222;
		if(right == 's') return 06000;
		if(right == 't') return 01000;
		return 0111;
	}

	// A chmod mode, octal (755) or symbolic clauses (u+x, go-w, a=r, u=rwX), applied to a path's current
	// mode the way chmod applies it. A clause naming none of u, g, o or a applies to all three, less the bits the umask
	// holds back. A folder keeps its setuid and setgid bits unless the mode names them.
	class modeChange {
	public:
		explicit modeChange(const std::string& written) : written(written) {
			if(isOctal()) return;
			for(const std::string& clause : text::split(",", written)) {
				if(regex::matches(CLAUSE, clause)) continue;
				fail("chmod takes an octal mode like 755 or a symbolic one like u+x, go-w or a=rX, not '" + written + "'");
			}
		}

		const std::string& text() const { return written; }

		mode_t appliedTo(mode_t mode, bool isFolder) const {
			if(isOctal()) return octal() | keptBits(mode, isFolder && written.size() <= MODE_DIGITS);
			for(const std::string& clause : text::split(",", written)) mode = withClause(clause, mode, isFolder);
			return mode & pathKind::MODE_BITS;
		}

	private:
		std::string written;

		bool isOctal() const { return regex::matches(OCTAL, written); }
		mode_t octal() const { return static_cast<mode_t>(std::stoul(written, nullptr, 8)); }

		static mode_t keptBits(mode_t mode, bool keepsSpecial) {
			if(!keepsSpecial) return 0;
			return mode & KEPT_BY_FOLDERS;
		}

		static mode_t withClause(const std::string& clause, mode_t mode, bool isFolder) {
			const std::size_t whoLength = ::text::leadingRun(clause, "ugoa");
			mode_t who = 0;
			for(const char letter : clause.substr(0, whoLength)) who |= whoBit(letter);
			mode_t settable = pathKind::MODE_BITS;
			if(whoLength == 0) {
				who = pathKind::MODE_BITS;
				settable = newFileMode::allowed(pathKind::MODE_BITS);
			}
			for(const regex::match& action : regex::all(ACTION, std::string_view(clause).substr(whoLength))) {
				const mode_t bits = rightBits(action[2], mode, isFolder) & who & settable;
				if(action[1] == "+") mode |= bits;
				if(action[1] == "-") mode &= ~bits;
				if(action[1] == "=") mode = (mode & ~who) | keptBits(mode, isFolder) | bits;
			}
			return mode;
		}

		// X is execute only for a folder, or a file someone may already execute.
		static mode_t rightBits(const std::string& letters, mode_t mode, bool isFolder) {
			mode_t bits = 0;
			for(const char letter : letters) {
				if(letter != 'X' || isFolder || (mode & 0111) != 0) bits |= rightBit(letter);
			}
			return bits;
		}
	};

	struct plannedChange {
		std::string path;
		mode_t before;
		mode_t after;
		bool isFolder;

		bool changes() const { return before != after; }
		bool gains(mode_t bit) const { return (before & bit) == 0 && (after & bit) != 0; }
		bool loses(mode_t bit) const { return (before & bit) != 0 && (after & bit) == 0; }
	};

	using changePlan = std::vector<plannedChange>;

	// A symlink given by name is changed through, as chmod does; a broken one has nothing to change.
	plannedChange planned(const std::string& path, const modeChange& change) {
		const std::optional<struct stat> status = files::status(path);
		if(!status) fail(shownPath::of(path) + " is a broken symlink; nothing was changed");
		const mode_t before = pathKind::modeOf(*status);
		const bool isFolder = pathKind::isFolder(*status);
		return {path, before, change.appliedTo(before, isFolder), isFolder};
	}

	// What only force=true does, and how to go on; both '' for a plan without such a change.
	struct danger {
		std::string problem;
		std::string remedy;

		bool exists() const { return !problem.empty(); }
	};

	danger dangerOf(const changePlan& plan, const std::string& mode) {
		Strings opened;
		Strings locked;
		for(const plannedChange& step : plan) {
			if(step.gains(S_IWOTH)) opened.push_back(step.path);
			if(step.isFolder && step.loses(S_IXUSR)) locked.push_back(step.path);
		}
		if(!opened.empty()) {
			return {mode + " would make " + briefList::ofPaths(opened) + " world-writable, so any user could change it",
				"force=true does it anyway"};
		}
		if(!locked.empty()) {
			return {mode + " takes execute off the folders " + briefList::ofPaths(locked)
				+ ", so nobody could enter them",
				"X keeps folders open (u=rwX,go=rX), or force=true does it anyway"};
		}
		return {};
	}

	// The change of every path of a call. What lies in a closed folder is planned once the change has opened that.
	class changeRun {
	public:
		changeRun(const modeChange& change, const Strings& roots, bool isForced) : change(change), isForced(isForced),
			canRepeat(distinctPlaces::overlap(roots)) {}

		// A path met before, by itself, through a link or in a folder, is one change.
		void plan(const std::string& path) {
			if(!canRepeat || places.add(places.reached(path))) pending.push_back(planned(path, change));
		}
		void planInside(const std::string& folder);
		// Refuses a danger before anything changes.
		void make();

		// Each path with the mode it had and the one it has now.
		const changePlan& steps() const { return done; }
		// Each path the system refused, with its reason.
		const Strings& failures() const { return refused; }
		// Why paths were left as they were, each a sentence.
		Strings omissions() const;
		bool isWhole() const { return refused.empty() && omissions().empty(); }

	private:
		const modeChange& change;
		bool isForced;
		bool canRepeat;
		distinctPlaces places;
		changePlan pending;
		changePlan done;
		Strings refused;
		Strings closed;
		danger inside;

		danger pendingDanger() const;
		void applyPending();
		Strings takeOpened();
	};

	void changeRun::planInside(const std::string& folder) {
		treeWalk walk({});
		walk.entries(folder, [&](const walkedEntry& entry) {
			if(!entry.isLink()) plan(entry.path());
		});
		closed.insert(closed.end(), walk.unreadable().begin(), walk.unreadable().end());
	}

	void changeRun::make() {
		const danger first = pendingDanger();
		if(first.exists()) fail(first.problem + "; nothing was changed. " + first.remedy);
		applyPending();
		for(Strings opened = takeOpened(); !opened.empty(); opened = takeOpened()) {
			for(const std::string& folder : opened) planInside(folder);
			inside = pendingDanger();
			if(inside.exists()) return;
			applyPending();
		}
	}

	danger changeRun::pendingDanger() const {
		if(isForced) return {};
		return dangerOf(pending, change.text());
	}

	void changeRun::applyPending() {
		for(plannedChange& step : pending) {
			if(step.changes() && !files::setMode(step.path, step.after)) {
				refused.push_back(shownPath::of(step.path) + " (" + files::lastProblem() + ")");
				step.after = step.before;
			}
			done.push_back(step);
		}
		pending.clear();
	}

	// The closed folders that can be read by now, no longer counted as closed.
	Strings changeRun::takeOpened() {
		Strings opened;
		Strings still;
		for(const std::string& folder : closed) {
			if(files::names(folder) && unreadableFolder::canEnter(folder)) {
				opened.push_back(folder);
			} else {
				still.push_back(folder);
			}
		}
		closed = still;
		return opened;
	}

	Strings changeRun::omissions() const {
		Strings reasons;
		if(inside.exists()) reasons.push_back(inside.problem + "; that was left as it is. " + inside.remedy);
		if(!closed.empty()) {
			reasons.push_back("could not read " + unreadableFolder::listed(closed) + ", so what is inside is unchanged");
		}
		return reasons;
	}

	std::string changeLine(const plannedChange& step) {
		const std::string shown = shownPath::marked(step.path) + ": ";
		if(!step.changes()) return shown + "already " + fileAttributes::permissions(step.after);
		return shown + fileAttributes::permissions(step.before) + " → " + fileAttributes::permissions(step.after) + " ("
			+ modeWords::change(step.before, step.after) + ")";
	}

	// Several paths: "changed 3 of 4 paths under tree/", then each change.
	void reportSeveral(const changePlan& plan, const Strings& roots, const std::string& ending) {
		Strings lines;
		for(const plannedChange& step : plan) {
			if(step.changes()) lines.push_back(changeLine(step) + "\n");
		}
		Strings shownRoots;
		for(const std::string& root : roots) shownRoots.push_back(shownPath::marked(root));
		ftReport::verdict("changed " + std::to_string(lines.size())
			+ " of " + quantity::readable(std::ssize(plan), "path", "paths")
			+ " under " + briefList::of(shownRoots) + ending);
		const std::size_t shown = std::min(lines.size(), SHOWN_CHANGES);
		for(std::size_t index = 0; index < shown; index++) ftReport::label(lines[index]);
		if(lines.size() > shown) ftReport::note(std::to_string(lines.size() - shown) + " more changed");
	}

	void report(const changeRun& run, const Strings& roots) {
		std::string ending;
		if(run.isWhole()) ending = ftReport::DONE;
		const changePlan& plan = run.steps();
		if(plan.size() == 1) {
			ftReport::verdict(changeLine(plan[0]) + ending);
		} else {
			reportSeveral(plan, roots, ending);
		}
		for(const plannedChange& step : plan) {
			ftReport::row("", step.path + text::format("\t%03o\n", static_cast<unsigned>(step.after)));
			if(!step.isFolder) ftReport::file(step.path);
		}
	}

	class chmodCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::chmod() {
	return std::make_unique<chmodCommand>();
}

std::string chmodCommand::name() const {
	return "chmod";
}

std::string chmodCommand::summary() const {
	return "change modes, octal or symbolic, saying before and after in words";
}

std::string chmodCommand::helpText() const {
	return "usage: ft chmod [--recursive] [--force] <mode> <path...>\n\n"
		"Sets each path's mode, octal (755) or symbolic (u+x, go-w, a=rX), and prints before and after\n"
		"in letters and octal with what changed in words. Refuses, changing nothing, a mode that makes a\n"
		"path world-writable or takes execute off a folder (nobody could enter it) unless --force.\n"
		"Without u, g, o or a (+w), the umask holds back its bits, as it does for chmod.\n"
		"--recursive also changes everything under each folder, symlinks inside left alone.\n"
		"A folder keeps setuid and setgid unless the mode names them: g-s, or five digits (00755).\n\n"
		+ argParser::optionsHelp(spec());
}

Json chmodCommand::spec() const {
	return Json::object({
		{"tool", "chmod"},
		{"input", nullptr},
		{"data", "path, octal mode"},
		{"examples", Json::list({Json::object({{"args", Json::list({"640", "{dir}/notes.txt"})}, {"expect", "result"}})})},
		{"description", "Change modes (chmod): mode=\"755\" or symbolic (u+x, go-w), paths=[...]; "
			"prints old -> new per path. "
			"Refuses a world-writable result or a folder losing execute unless force=true. "
			"recursive=true for everything below."},
		{"params", Json::object({
			{"mode", Json::object({{"type", "string"}, {"cli", "positional"}, {"required", true},
				{"description", "Octal (755) or symbolic (u+x, go-w, a=rX)"}})},
			{"paths", sharedParams::param("paths", Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
			{"recursive", Json::object({{"type", "boolean"}, {"cli", "--recursive"}, {"aliases", Json::list({"-R", "-r"})},
				{"terse", true},
				{"description", "Everything under each folder too"}})},
			{"force", Json::object({{"type", "boolean"}, {"cli", "--force"},
				{"description", "Allow world-writable, or folders losing execute"}})},
		})},
		{"records", true},
	});
}

int chmodCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	if(parsed.positional.size() < 2) fail("usage: ft chmod [--recursive] [--force] <mode> <path...>");
	const modeChange change(parsed.positional[0]);
	caseMisses globCaseMisses;
	const Strings roots = givenFiles::existing(Strings(parsed.positional.begin() + 1, parsed.positional.end()),
		globCaseMisses);
	changeRun run(change, roots, parsed.flags.has("--force"));
	for(const std::string& root : roots) {
		run.plan(root);
		if(parsed.flags.has("--recursive") && files::isFolder(root)) run.planInside(root);
	}
	run.make();
	if(run.steps().size() == 1 && !run.failures().empty()) fail("cannot change " + run.failures()[0]);
	report(run, roots);
	globCaseMisses.writeNote(pathGlob::caseSelector(globCaseMisses));
	if(!run.failures().empty()) ftReport::note("could not change " + briefList::of(run.failures()));
	for(const std::string& reason : run.omissions()) ftReport::note(reason);
	if(run.isWhole()) return FT_OK;
	return FT_ERROR;
}
