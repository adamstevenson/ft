#pragma once
#include "orderedMap.h"
#include "text.h"

#include <set>
#include <string>
#include <vector>

// The names a batch's edits put others in place of, and the lines of the file that still hold them once all its edits
// are made. A name that another edit puts in was traded and not renamed, and a line the batch wrote is as it was meant.
// Measured: Sonnet 5 was to change every call of a function in a file, changed the first of two and reported all done.
class leftNames {
public:
	struct renaming {
		std::string name;
		std::size_t number = 0;
	};

	struct namedLine {
		std::string number;
		std::string text;
	};

	// The lines of a text with the name as a whole word.
	static std::vector<namedLine> linesWith(const std::string& name, const std::string& text);
	// The numbers of those in an edited text, less the ones the edits wrote.
	static Strings linesKeeping(const std::string& name, const std::string& original, const std::string& updated);

	// Remembers what an edit writes, and the name it does nothing but put another in place of. The anchor is '' for an
	// edit that has none.
	void add(const std::string& anchor, const std::string& replacement, std::size_t number);
	// "edit #2 put load_all in place of load, which still stands on line 68; ..." for each name on a few lines yet.
	Strings wordsFor(const std::string& original, const std::string& updated) const;

	// By the old name.
	const orderedMap<std::string, renaming>& all() const { return renamings; }
	bool putsIn(const std::string& name) const { return putIn.contains(name); }

private:
	// By the old name, the first edit that replaced it.
	orderedMap<std::string, renaming> renamings;
	// The names some edit writes where it had none.
	std::set<std::string> putIn;
};
