#include "argParser.h"
#include "commands.h"
#include "emptyRule.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "gitTracking.h"
#include "ruleSelection.h"
#include "shownPath.h"
#include "transferJob.h"
#include "wording.h"

#include <algorithm>

namespace {
	const transferVerb VERB = {"move", "moved", false};
	constexpr const char* RULE_USAGE = "usage: ft mv [--name <glob>] [--regex <pcre>] [--recursive] <folder...> <to>: "
		"a rule selects from from, not from moves";

	// Every refusal first (a merge, two files for one place, an overwrite unless forced), then the moves.
	void checkAndMove(transferJob& job, const flagValues& flags) {
		job.refuseMerges();
		job.refuseSharedPlaces();
		if(!flags.has("--force")) job.refuseOverwrites();
		job.moveAll();
	}

	void writeNotes(const Strings& tracked, const Strings& crossings) {
		if(!tracked.empty()) {
			ftReport::note("git tracks " + briefList::ofPaths(tracked)
				+ "; it shows a rename once the old name and the new one are both staged (git add)");
		}
		if(!crossings.empty()) {
			ftReport::note(briefList::of(crossings)
				+ " went to another filesystem, so ft copied it and then deleted the original");
		}
	}

	// "3 files were renamed (inbox/a-2025-11-18.csv -> ledger/2025/11/2025-11-18.csv); {0} is the regex's whole
	// match, not the file name; a to ending in / keeps each name", for a to whose groups gave files new names;
	// '' when each kept its own. Measured: to="ledger/{1}/{2}/{0}" renamed every file and took two calls to undo.
	std::string renamedWords(const std::vector<transferJob::pathPair>& pairs, const destinationTemplate& to) {
		if(!to.readsGroups()) return "";
		const auto isRenamed = [](const transferJob::pathPair& pair) { return files::nameOf(pair.first)
			!= files::nameOf(pair.second); };
		const auto first = std::find_if(pairs.begin(), pairs.end(), isRenamed);
		if(first == pairs.end()) return "";
		const long long count = std::count_if(first, pairs.end(), isRenamed);
		std::string words = quantity::of(count, "file was renamed", "files were renamed")
			+ " (" + shownPath::of(first->first) + " -> "
			+ shownPath::of(first->second) + ")";
		if(to.readsWholeMatch()) words += "; {0} is the regex's whole match, not the file name";
		return words + "; a to ending in / keeps each name";
	}

	// mv by rule: the files the rule selects in the folders given, each sent where the to template puts it.
	int moveSelected(const parsedArguments& parsed) {
		const flagValues& flags = parsed.flags;
		if(flags.has("--pairs") || parsed.positional.size() < 2) fail(RULE_USAGE);
		emptyRule::refuse(flags);
		const destinationTemplate to(parsed.positional.back(), flags.text("--regex"));
		ruleSelection selection(flags);
		const Strings selected = selection.pick(Strings(parsed.positional.begin(), parsed.positional.end() - 1));
		if(selected.empty()) return ftReport::noResult(selection.nothingSentence(VERB.done));
		std::vector<transferJob::pathPair> pairs;
		for(const std::string& path : selected) pairs.emplace_back(path, to.destinationOf(path));
		transferJob job = transferJob::planPairs(pairs, VERB, flags.has("--parents") || to.readsGroups());
		const Strings tracked = gitTracking::trackedOf(job.sources());
		checkAndMove(job, flags);
		job.printSelectionReport(selection.described());
		selection.notes();
		const std::string renamed = renamedWords(pairs, to);
		if(!renamed.empty()) ftReport::note(renamed);
		writeNotes(tracked, job.shownCrossings());
		return FT_OK;
	}

	class mvCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::mv() {
	return std::make_unique<mvCommand>();
}

std::string mvCommand::name() const {
	return "mv";
}

std::string mvCommand::summary() const {
	return "move or rename files and folders, never overwriting unless forced";
}

std::string mvCommand::helpText() const {
	return "usage: ft mv [--force] <from...> <to>\n\n"
		"Moves or renames each path. With one source, to is its new path, or an existing\n"
		"folder to move it into; several sources need to to be an existing folder.\n\n"
		"RULES:\n"
		"  1. An existing file is never replaced without --force; the refusal names each\n"
		"     one, and nothing moves.\n"
		"  2. A folder never moves into itself, and never merges into an existing folder.\n"
		"  3. Nothing is staged. For a source git tracks a note says so: git shows a\n"
		"     rename once the old name and the new one are both added.\n"
		"  4. Across filesystems the move copies, then deletes the original.\n"
		"  5. The paths move in the order given, and each is checked against the files as\n"
		"     the ones before it will leave them: b to c, then a to b replaces nothing.\n\n"
		"BY RULE: with --name or --regex the from paths are folders, and the files in them\n"
		"whose name matches (folders never) move; --recursive selects below them too, and\n"
		"without it the matches below are named in a note. In to, {1}, {2}... are the\n"
		"regex's groups on each file's name, and their folders are created; a to ending\n"
		"in / or naming an existing folder keeps each file's name. Every move is checked\n"
		"first and listed; a rule that matches nothing exits 2.\n"
		"  ft mv --regex '(\\d{4})-(\\d{2})-\\d{2}\\.csv$' inbox 'ledger/{1}/{2}/'\n\n"
		+ argParser::optionsHelp(spec());
}

Json mvCommand::spec() const {
	Json params = transferJob::params("New path, or a folder to move into").with(ruleSelection::params());
	params["moves"]["fieldsHelp"] = "; to move by a rule, from=\"<folder>\" with name or regex and to, in place of moves";
	return Json::object({
		{"tool", "mv"},
		{"input", nullptr},
		{"data", "destination path"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/notes.txt", "{dir}/moved.txt"})},
			{"expect", "result"}})})},
		{"description", "Move or rename (mv): from=\"a\" to=\"b\"; from=[\"a\",\"b\"] to=\"dir\"; moves=[{from,to},...]. "
			"from=\"d\" with name or regex (name PCRE) moves and lists d's matching files (recursive=true: below too); "
			"to=\"out/{1}/\" reads regex groups, making folders. All checked first; never overwrites unless force=true."},
		{"params", params},
		{"requiredOneOf", Json::list({"from", "moves"})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int mvCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	if(ruleSelection::asked(parsed.flags)) return moveSelected(parsed);
	transferJob job = transferJob::fromCommandLine(parsed, VERB, "mv");
	const Strings tracked = gitTracking::trackedOf(job.sources());
	checkAndMove(job, parsed.flags);
	job.printReport();
	writeNotes(tracked, job.shownCrossings());
	return FT_OK;
}
