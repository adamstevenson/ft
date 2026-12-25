#pragma once
#include "editPayload.h"
#include "hookMemory.h"
#include "houseStyle.h"
#include "orderedMap.h"

#include <string>
#include <vector>

// What a turn has edited and what the linter found in it: written by the linter after each edit, read by the gate when
// the turn is about to end.
class sessionEdits {
public:
	explicit sessionEdits(const std::string& session);

	// What a call did to one file, and what was found in it.
	struct judgedEdit {
		std::string path;
		editPayload::fileEdit edit;
		std::vector<houseStyle::finding> found;
	};

	// Several edits of a file are one change, so what they wrote and what was found in it add up. A finding goes when a
	// later edit replaces its line. Answers whether they could be kept; else the reason is in files::lastProblem().
	[[nodiscard]] bool add(const std::vector<judgedEdit>& edits);

	// How many lines were changed, by path.
	orderedMap<std::string, long long> touched() const;
	// The end of what was written into a file, which is what is still in question.
	std::string writtenInto(const std::string& path) const;
	// The findings to fix in these files. One that is not true of the file any more is answered, whatever changed it.
	Strings mustFix(const Strings& paths) const;

	// Counts one more hold of the turn; how many there are now. Fails when the count cannot be kept: a turn held then
	// would be held for ever.
	long long countHold();
	// The next turn starts from nothing.
	void clear();

private:
	hookMemory memory;
	Json state;
};
