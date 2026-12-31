#include "transferJob.h"

#include "absentPaths.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "givenPath.h"
#include "listingNotes.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "unreadableFolder.h"
#include "wording.h"

#include <cerrno>

namespace {
	// A folder is shown as "dir/", so a report tells it from a file.
	std::string marked(const std::string& path, bool isFolder) {
		if(isFolder) return shownPath::of(path) + "/";
		return shownPath::of(path);
	}

	// The name a source takes in a folder: its own, also for one given as .. or as a path that ends in it.
	std::string landingName(const std::string& source) {
		const std::string name = files::nameOf(source);
		if(name != "." && name != "..") return name;
		return files::nameOf(files::resolved(source).value_or(source));
	}

	// "; to keep each name, end to with / (archive/)" when neither source keeps its name at the shared place.
	std::string keepNamesHint(const std::string& destination, const std::string& source, const std::string& otherSource) {
		const std::string name = files::nameOf(destination);
		if(name == files::nameOf(source) || name == files::nameOf(otherSource)) return "";
		return "; to keep each name, end to with / (" + text::trimRight(shownPath::of(destination), "/") + "/)";
	}
}

Json transferJob::params(const std::string& toText) {
	const Json pair = Json::object({
		{"type", "object"},
		{"properties", Json::object({{"from", Json::object({{"type", "string"}})},
			{"to", Json::object({{"type", "string"}})}})},
		{"required", Json::list({"from", "to"})},
	});
	return Json::object({
		{"from", Json::object({{"type", Json::list({"string", "array"})}, {"cli", "positional"}, {"path", true},
			{"needs", "to"}, {"description", "A path or a list"}})},
		{"to", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"description", toText}})},
		{"moves", Json::object({{"type", "array"}, {"cli", "positional"}, {"flag", "--pairs"}, {"path", true},
			{"items", pair},
			{"fields", Json::list({"from", "to"})}, {"terse", true}, {"description", "Pairs, all or none"}})},
		{"parents", Json::object({{"type", "boolean"}, {"cli", "--parents"}, {"terse", true},
			{"description", "Create missing folders"}})},
		{"force", Json::object({{"type", "boolean"}, {"cli", "--force"}, {"terse", true},
			{"description", "Replace existing files"}})},
	});
}

transferJob transferJob::fromCommandLine(const parsedArguments& parsed, const transferVerb& verb,
	const std::string& command) {
	const Strings& given = parsed.positional;
	const bool makesParents = parsed.flags.has("--parents");
	const std::size_t count = given.size();
	if(parsed.flags.has("--pairs")) {
		if(count == 0 || count % 2 != 0) {
			fail("usage: ft " + command + " --pairs <from> <to> [<from> <to>...]: paths come in pairs");
		}
		std::vector<pathPair> pairs;
		for(std::size_t index = 0; index < count; index += 2) pairs.emplace_back(given[index], given[index + 1]);
		return planPairs(pairs, verb, makesParents);
	}
	if(count < 2) fail("usage: ft " + command + " [--force] [--parents] <from...> <to>: give both from and to");
	return plan(Strings(given.begin(), given.end() - 1), given.back(), verb, makesParents);
}

transferJob transferJob::plan(const Strings& sources, const std::string& to, const transferVerb& verb,
	bool makesParents) {
	transferJob job;
	job.verb = verb;
	job.isInto = files::isFolder(to);
	job.to = givenPath::tidy(to);
	std::string newFolder;
	if(!job.isInto) {
		givenPath::requireCreatable(job.to);
		job.refuseNoFolder(to, sources.size());
		newFolder = job.missingFolder(files::folderOf(job.to), makesParents);
	}
	job.refuseMissing(sources);
	for(const std::string& given : sources) {
		job.settleLast();
		const std::string source = givenPath::tidy(given);
		std::string destination = job.to;
		if(job.isInto) destination += "/" + landingName(source);
		job.addMove(source, destination, newFolder);
	}
	return job;
}

transferJob transferJob::planPairs(const std::vector<pathPair>& pairs, const transferVerb& verb, bool makesParents) {
	transferJob job;
	job.verb = verb;
	job.isPaired = true;
	Strings sources;
	for(const auto& [from, to] : pairs) sources.push_back(from);
	job.refuseMissing(sources);
	for(const auto& [from, to] : pairs) {
		job.settleLast();
		const std::string source = givenPath::tidy(from);
		std::string destination = givenPath::tidy(to);
		std::string newFolder;
		// A folder that an earlier pair moves away leaves its path free to be the new one.
		if(files::isFolder(to) && job.tree.isFolder(job.tree.endOf(to))) {
			destination += "/" + landingName(source);
		} else {
			givenPath::requireCreatable(destination);
			// A folder may be renamed to a path written with the slash of a folder.
			if(!fileTree::isFolder(source)) job.refuseNoFolder(to, 1);
			newFolder = job.missingFolder(files::folderOf(destination), makesParents);
		}
		job.addMove(source, destination, newFolder);
	}
	return job;
}

Strings transferJob::sources() const {
	Strings paths;
	for(const move& move : moves) paths.push_back(move.from.path);
	return paths;
}

// Every missing source named in one refusal, before anything changes.
void transferJob::refuseMissing(const Strings& sources) const {
	Strings missing;
	for(const std::string& given : sources) {
		const std::string source = givenPath::tidy(given);
		if(!fileTree::occupied(source)) missing.push_back(source);
	}
	if(missing.empty()) return;
	std::string named = absentPaths::words(missing);
	if(sources.size() > 1) named += "; nothing was " + verb.done;
	fail(named);
}

void transferJob::refuseNoFolder(const std::string& given, std::size_t sourceCount) const {
	const std::string shown = shownPath::of(given);
	if(sourceCount > 1) {
		fail(std::to_string(sourceCount) + " paths can only go into an existing folder, and " + shown + " is not one");
	}
	if(text::endsWith(given, "/")) fail(shown + " is not an existing folder; nothing was " + verb.done);
}

// One that cannot be there, as it is under a file, is refused in any case.
std::string transferJob::missingFolder(const std::string& folder, bool makesParents) const {
	if(tree.isFolder(tree.endOf(folder))) return "";
	std::string existing = folder;
	while(!tree.isOccupied(tree.placeOf(existing))) existing = files::folderOf(existing);
	const std::string shown = shownPath::of(folder);
	if(!tree.isFolder(tree.endOf(existing))) {
		fail(shownPath::of(existing) + " is a file, so " + shown + " cannot be a folder; nothing was " + verb.done);
	}
	if(!makesParents) fail("the folder " + shown + " does not exist; parents=true (--parents) creates it"
		+ toolMentions::advice(", or ft mkdir"));
	return folder;
}

void transferJob::settleLast() {
	if(moves.empty()) return;
	const move& last = moves.back();
	tree.makeFolder(files::folderOf(last.to.place));
	tree.copy(last.from.place, last.to.place);
	if(!verb.leavesSources) tree.remove(last.from.place);
}

void transferJob::addMove(const std::string& source, const std::string& destination, const std::string& newFolder) {
	const placedPath from = {source, tree.placeOf(source)};
	const placedPath to = {destination, tree.placeOf(destination)};
	refuseSwap(from, to);
	refuseDisturbed(from);
	refuseSelf(from, to);
	refuseTaken(from, to);
	if(newFolder.empty() && !tree.isFolder(files::folderOf(to.place))) {
		fail(shownPath::of(files::folderOf(destination)) + "/ would be gone before " + shownPath::of(source)
			+ " goes into it; nothing was " + verb.done);
	}
	const bool crosses = !fileTree::sameMount(source, tree.lastingFolderAbove(to.place));
	landedAt[to.place] = moves.size();
	moves.push_back({from, to, tree.isFolder(from.place), crosses, newFolder, copyPlan::of(tree, from, to)});
}

// Neither of the two can go first.
void transferJob::refuseSwap(const placedPath& source, const placedPath& destination) const {
	const std::string before = untouched.placeOf(source.path);
	for(const move& earlier : moves) {
		if(before != earlier.to.place || destination.place != earlier.from.place) continue;
		fail(shownPath::of(earlier.from.path) + " and " + shownPath::of(source.path) + " would take each other's place; "
			"nothing was " + verb.done + ". Move one of them to a third name in a call of its own first");
	}
}

void transferJob::refuseDisturbed(const placedPath& source) const {
	if(moves.empty()) return;
	const std::string before = untouched.placeOf(source.path);
	if(tree.originOf(source.place) == before) return;
	const std::string shown = shownPath::of(source.path);
	std::string reason = "an earlier path of the call changes where " + shown + " leads";
	for(const move& earlier : moves) {
		const std::string cause = shownPath::of(earlier.from.path);
		if(!verb.leavesSources && before == earlier.from.place) fail(shown + " is named twice; nothing was " + verb.done);
		if(files::isAtOrInside(before, earlier.to.place)) {
			reason = cause + " would take the place of " + shown + " before that is " + verb.done;
		} else if(!verb.leavesSources && files::isInside(before, earlier.from.place)) {
			reason = shown + " would be gone with " + cause + " before its turn";
		}
	}
	fail(reason + "; nothing was " + verb.done + ". Name " + shown + " first");
}

// A path onto itself, or a folder into its own tree, would destroy what it carries.
void transferJob::refuseSelf(const placedPath& source, const placedPath& destination) const {
	const std::string shown = shownPath::of(source.path);
	if(source.place == destination.place) fail(shown + " is already at " + shownPath::of(destination.path));
	if(!tree.isFolder(source.place) || !files::isInside(destination.place, source.place)) return;
	fail("cannot " + verb.act + " the folder " + shown + "/ into itself (" + shownPath::of(destination.path) + ")");
}

void transferJob::refuseTaken(const placedPath& source, const placedPath& destination) const {
	const auto taken = landedAt.find(destination.place);
	if(taken == landedAt.end() || !tree.isOccupied(destination.place)) return;
	const std::string& other = moves[taken->second].from.path;
	fail(shownPath::of(other) + " and " + shownPath::of(source.path) + " would both land on "
		+ shownPath::of(destination.path) + "; nothing was " + verb.done
		+ keepNamesHint(destination.path, source.path, other));
}

void transferJob::createFolderOf(const move& move) const {
	if(move.newFolder.empty() || files::makeFolder(move.newFolder, 0777, true)) return;
	fail("cannot create " + shownPath::of(move.newFolder) + ": " + files::lastProblem());
}

void transferJob::refuseMerges() const {
	for(const move& move : moves) {
		if(!move.plan.mergesIntoFolder()) continue;
		std::string standing = "/ already exists";
		if(!fileTree::occupied(move.to.path)) standing = "/ would be there before " + shownPath::of(move.from.path);
		fail(shownPath::of(move.to.path) + standing + ", and a " + verb.act
			+ " does not merge folders: pick a new name" + toolMentions::advice(", or merge with ft cp --force"));
	}
}

void transferJob::refuseSharedPlaces() const {
	std::string hint;
	if(verb.leavesSources) hint = ". force=true (--force) lets the later one replace the earlier";
	for(const move& move : moves) {
		for(const copyPlan::landing& landing : move.plan.landingsOnMoved()) {
			fail(shownPath::of(landing.occupant) + " and " + shownPath::of(landing.from) + " would both land on "
				+ shownPath::of(landing.to) + "; nothing was " + verb.done + hint);
		}
	}
}

void transferJob::refuseOverwrites() {
	standing = standingFile::refused;
	const Strings existing = replaced();
	if(existing.empty()) return;
	fail("would overwrite " + quantity::of(existing.size(), "existing file", "existing files")
		+ ": " + briefList::ofPaths(existing)
		+ "; nothing was "
		+ verb.done + ". force=true (--force) replaces them");
}

Strings transferJob::copyAll() const {
	for(const move& move : moves) move.plan.refuseUncopyable();
	Strings handedOver;
	for(const move& move : moves) {
		createFolderOf(move);
		const Strings paths = move.plan.run(standing);
		handedOver.insert(handedOver.end(), paths.begin(), paths.end());
	}
	return handedOver;
}

void transferJob::moveAll() {
	for(const move& move : moves) {
		if(move.crosses) move.plan.refuseUncopyable();
	}
	std::size_t done = 0;
	for(move& move : moves) {
		createFolderOf(move);
		if(!move.crosses) rename(move, done);
		if(move.crosses) {
			move.plan.run(standing);
			move.plan.keepAccess();
			fileTree::removeOriginal(move.from.path);
		}
		done++;
	}
}

void transferJob::rename(move& move, std::size_t movedBefore) const {
	if(isRenamed(move)) return;
	const int problem = errno;
	const std::string reason = files::lastProblem();
	// Some filesystems refuse a rename that nothing told of beforehand.
	move.crosses = problem == EXDEV;
	if(move.crosses) return move.plan.refuseUncopyable();
	const std::string progress = " after moving " + std::to_string(movedBefore) + " of " + std::to_string(moves.size())
		+ " paths";
	if(problem == EEXIST && standing == standingFile::refused) {
		fail("would overwrite " + shownPath::of(move.to.path) + ", which was not there before; stopped" + progress
			+ ". force=true (--force) replaces it");
	}
	fail("cannot move " + shownPath::of(move.from.path) + progress + ": " + reason);
}

bool transferJob::isRenamed(const move& move) const {
	if(standing == standingFile::refused) return freePlace::take(move.from.path, move.to.path);
	return files::rename(move.from.path, move.to.path);
}

Strings transferJob::shownCrossings() const {
	Strings crossings;
	for(const move& move : moves) {
		if(move.crosses) crossings.push_back(marked(move.to.path, move.isFolder));
	}
	return crossings;
}

void transferJob::printReport() const {
	ftReport::verdict(verdictOf(summary()));
	ftReport::label(sideEffects());
	for(const move& move : moves) {
		ftReport::row("", shownPath::whole(move.to.path) + "\n");
		ftReport::file(move.to.path);
	}
	const std::string compare = comparisonNote();
	if(!compare.empty()) ftReport::note(compare);
	const Strings closed = uncounted();
	if(!closed.empty()) ftReport::note("moved whole, but the count lacks what is in " + unreadableFolder::listed(closed));
}

void transferJob::printSelectionReport(const std::string& selected) const {
	ftReport::verdict(verdictOf(verb.done + " " + quantity::of(moves.size(), "path", "paths")
		+ " " + selected + " (" + tally().label() + ")"));
	ftReport::label(sideEffects());
	for(const move& move : moves) {
		ftReport::row(shownPath::of(move.from.path) + " -> " + shownPath::of(move.to.path) + "\n",
			shownPath::whole(move.to.path) + "\n");
		ftReport::file(move.to.path);
	}
}

// A copy leaves every file where it was, so one too many does no harm.
std::string transferJob::verdictOf(const std::string& change) const {
	if(verb.leavesSources) return change + ftReport::DONE;
	return nameLookAlikes::verdict(change, sources());
}

Strings transferJob::uncounted() const {
	Strings paths;
	for(const move& move : moves) {
		for(const std::string& folder : move.plan.closedFolders()) {
			paths.push_back(move.to.path + folder.substr(move.from.path.size()));
		}
	}
	return paths;
}

Strings transferJob::replaced() const {
	Strings paths;
	for(const move& move : moves) {
		paths.insert(paths.end(), move.plan.replaced().begin(), move.plan.replaced().end());
		for(const copyPlan::landing& landing : move.plan.landingsOnMoved()) paths.push_back(landing.to);
	}
	return paths;
}

transferTally transferJob::tally() const {
	transferTally total;
	for(const move& move : moves) total.add(move.plan.tally());
	return total;
}

std::string transferJob::summary() const {
	const std::string label = tally().label();
	const std::string count = std::to_string(moves.size());
	if(moves.size() == 1) {
		const move& only = moves[0];
		return verb.done + " " + marked(only.from.path, only.isFolder)
			+ " to " + marked(only.to.path, only.isFolder) + " (" + label + ")";
	}
	Strings named;
	for(const move& move : moves) {
		if(isPaired) {
			named.push_back(marked(move.from.path, move.isFolder) + " -> " + marked(move.to.path, move.isFolder));
		} else {
			named.push_back(marked(files::nameOf(move.from.path), move.isFolder));
		}
	}
	if(isPaired) return verb.done + " " + count + " paths (" + label + "): " + briefList::of(named);
	return verb.done + " " + count + " paths into " + shownPath::of(to) + "/ (" + label + "): " + briefList::of(named);
}

// A line each for the folders created, the existing files replaced and the folders merged into, or ''.
std::string transferJob::sideEffects() const {
	std::string report;
	Strings created;
	for(const move& move : moves) {
		if(!move.newFolder.empty()) created.push_back(marked(move.newFolder, true));
	}
	if(!created.empty()) {
		report += "created " + quantity::of(created.size(), "folder", "folders") + ": " + briefList::of(created) + "\n";
	}
	const Strings overwritten = replaced();
	if(!overwritten.empty()) {
		report += "replaced " + quantity::of(overwritten.size(), "existing file", "existing files")
			+ ": " + briefList::ofPaths(overwritten) + "\n";
	}
	Strings merged;
	for(const move& move : moves) {
		if(move.plan.mergesIntoFolder()) merged.push_back(marked(move.to.path, true));
	}
	if(!merged.empty()) {
		report += "merged into " + quantity::of(merged.size(), "existing folder", "existing folders")
			+ ": " + briefList::of(merged) + "\n";
	}
	return report;
}

// For a folder copied whole, how to tell later which of its files changed: by their bytes, since a listing's
// size and modified time can match for a changed file. Measured: two runs copied a folder, ran a script that
// rewrote one file at the same length and set its time back, and compared two listings by size. '' otherwise.
std::string transferJob::comparisonNote() const {
	if(!verb.leavesSources) return "";
	for(const move& move : moves) {
		if(!move.isFolder) continue;
		const std::string copy = shownPath::of(move.to.path);
		const std::string source = shownPath::of(move.from.path);
		return toolMentions::advice("to tell later which files under " + source
			+ " changed, ft_diff file=\"" + copy + "\" against=\"" + source + "\" compares the two"
			" folders file by file by their bytes; sizes and modified times in two listings can match for a file"
			" whose bytes changed");
	}
	return "";
}
