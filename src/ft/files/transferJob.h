#pragma once
#include "argParser.h"
#include "copyPlan.h"
#include "json.h"
#include "plannedTree.h"
#include "text.h"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// A command that transfers: what it does, and how its messages name it, "move" and "moved".
struct transferVerb {
	std::string act;
	std::string done;
	bool leavesSources;
};

// One ft mv or ft cp worked out in full before anything changes: where each source lands, what
// it carries and which files it would replace. The transfers are done in the order given, so each is checked
// against the disk as those before it leave it. A `to` that is an existing folder takes
// the sources inside it; any other `to` is the new path of a single source.
class transferJob {
public:
	// Where a path is taken from, and where to.
	using pathPair = std::pair<std::string, std::string>;

	// The parameters ft mv and ft cp share; toText says what to means for the command.
	static Json params(const std::string& toText);
	// The job a command line asks for: <from...> <to>, or with --pairs <from> <to> <from> <to> ...
	static transferJob fromCommandLine(const parsedArguments& parsed, const transferVerb& verb,
		const std::string& command);
	// Each source to its own destination, every pair checked before anything changes: a missing
	// source, a missing target folder (unless parents), two sources bound for one place.
	static transferJob planPairs(const std::vector<pathPair>& pairs, const transferVerb& verb, bool makesParents);

	// The sources as given, tidied.
	Strings sources() const;
	// A move cannot merge two folders in one step, so an existing folder is refused before the
	// overwrite check would list its files.
	void refuseMerges() const;
	// A file that lands where an earlier transfer of the job has just put another.
	void refuseSharedPlaces() const;
	// The files it would replace, and from then on any that appears before its transfer is done.
	void refuseOverwrites();

	// Answers the replaced files that have another owner or group now.
	Strings copyAll() const;
	// Renames each source into place; one bound for another filesystem is copied there and the
	// original deleted, since rename cannot cross filesystems.
	void moveAll();

	// The destinations on another filesystem than their source, as a report shows them.
	Strings shownCrossings() const;
	// The summary as the verdict, the replacements and merges under it, and for a pipe step each
	// destination: its path as data, and the file it names.
	void printReport() const;
	// The report of a move by rule: the count and the rule as the verdict, the folders made, then each move
	// on a row of its own, so the count needs no recounting and every destination is shown.
	void printSelectionReport(const std::string& selected) const;

private:
	struct move {
		placedPath from;
		placedPath to;
		bool isFolder;
		bool crosses;
		// The missing folder it goes into, which parents=true creates just before it; '' when there is one.
		std::string newFolder;
		copyPlan plan;
	};

	transferVerb verb;
	standingFile standing = standingFile::replaced;
	std::string to;
	bool isInto = false;
	std::vector<move> moves;
	// The disk as it is, and as the moves but the last leave it.
	plannedTree untouched;
	plannedTree tree;
	// Each place a move takes => the move.
	std::unordered_map<std::string, std::size_t> landedAt;
	// Each source with its own destination (moves=[{from, to}]) rather than all bound for one to.
	bool isPaired = false;

	static transferJob plan(const Strings& sources, const std::string& to, const transferVerb& verb, bool makesParents);
	void refuseMissing(const Strings& sources) const;
	// A to that is no folder, for more than one source or with the slash of a folder.
	void refuseNoFolder(const std::string& given, std::size_t sourceCount) const;
	// The folder when it is missing and parents=true lets it be created, '' when it is there.
	std::string missingFolder(const std::string& folder, bool makesParents) const;
	// Puts the last move into the tree, which then stands as the next one meets it.
	void settleLast();
	void addMove(const std::string& source, const std::string& destination, const std::string& newFolder);
	// Two paths that take each other's place.
	void refuseSwap(const placedPath& source, const placedPath& destination) const;
	// A source that an earlier move takes away or puts something else in the place of.
	void refuseDisturbed(const placedPath& source) const;
	void refuseSelf(const placedPath& source, const placedPath& destination) const;
	// A destination that is that of an earlier move.
	void refuseTaken(const placedPath& source, const placedPath& destination) const;
	void createFolderOf(const move& move) const;
	// Marks the move as crossing when the system refuses the rename for that.
	void rename(move& move, std::size_t movedBefore) const;
	bool isRenamed(const move& move) const;

	// Folders moved whole that could not be read, by the paths they have now.
	Strings uncounted() const;
	Strings replaced() const;
	transferTally tally() const;
	std::string summary() const;
	std::string verdictOf(const std::string& change) const;
	std::string sideEffects() const;
	std::string comparisonNote() const;
};
