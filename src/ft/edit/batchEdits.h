#pragma once
#include "argParser.h"
#include "batchSegments.h"
#include "editChecks.h"
#include "editPlace.h"
#include "landedEdits.h"
#include "leftNames.h"
#include "lineHint.h"
#include "lineHistory.h"
#include "textEdit.h"

#include <optional>
#include <string>
#include <vector>

// One file's edits, applied in order to a running buffer, so a later edit sees an earlier one's result and two
// may touch the same line. An edit that cannot be made refuses them all, and every one that cannot is named.
class batchEdits {
public:
	struct outcome {
		std::string updated;
		lineHistory lines;
		long long editCount = 0;
		// One per slip an edit looks like, a name left behind among them.
		Strings checks;
		// What was done beyond the words of the edits.
		Strings notes;
		// landedEdits::words().
		std::string landed;
	};

	// Whether an edit names a line, so that the original's have to be known. Following them takes time, and a file of
	// many short lines takes several times its size to list them.
	static bool nameLines(const std::vector<batchSegment>& segments);
	// The lines are those of the original, or none when no edit names one and each ends in \n alone.
	static outcome apply(const std::string& original, lineHistory lines,
		const std::vector<batchSegment>& segments, const std::string& path, const flagValues& flags);
	// What a batch that was refused does against the file's habits, a line per edit, since it is now written anew.
	static std::string habitWords(const std::string& original, const std::vector<batchSegment>& segments);
	// The names these edits put others in place of.
	static leftNames renamedIn(const std::vector<batchSegment>& segments);

private:
	// A replace or delete, with the text to put in the anchor's place.
	struct command {
		const batchSegment& segment;
		std::string replacement;
	};

	const std::string& original;
	const std::string& path;
	const flagValues& flags;
	// Whether anything asks for the lines: a line number, or line endings to put back.
	bool needsLines;
	outcome result;
	editChecks checks;
	landedEdits landed;
	// Where the text now holds what earlier edits wrote.
	std::vector<editPlace> written;
	// The numbers of the edits that took a blank line beyond their anchor.
	Strings blankTakers;

	batchEdits(const std::string& original, lineHistory lines, const std::vector<batchSegment>& segments,
		const std::string& path, const flagValues& flags);
	static std::vector<command> commandsIn(const std::vector<batchSegment>& segments);
	void run(const command& command, std::size_t number);
	std::vector<textEdit> resolved(const command& command, std::size_t number);
	textEdit editAt(std::size_t offset, const command& command) const;
	std::vector<textEdit> everyOccurrence(const command& command) const;
	std::size_t siteOf(const std::string& anchor, const std::optional<lineHint>& hint, std::size_t number);
	std::optional<std::size_t> onlyUntouchedSite(const std::string& anchor) const;
	void rememberWritten(const std::vector<textEdit>& edits);
	void noteTakenBlanks();
	void splice(const std::vector<textEdit>& edits);
};
