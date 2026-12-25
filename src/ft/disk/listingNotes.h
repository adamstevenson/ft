#pragma once
#include "argParser.h"
#include "text.h"

#include <string>
#include <sys/stat.h>

// Text files of one listing whose line endings differ: the odd ones out are named, since no row shows an ending and
// a search for \r is easy to write wrong (\\r finds a backslash and r written as text).
class lineEndingMix {
public:
	// "1 of these 5 text files has CRLF (Windows) line endings: docs/a.txt; the rest LF", '' when they agree.
	static std::string note(const Strings& paths);
};

// Names that end in a mark (an extension such as .tmp, or a closing symbol such as ~) beside names that hold the same
// mark elsewhere (notes.tmp.md, ~draft.txt). A rule "ends in .tmp" picked from the rows by eye takes the look-alikes
// too. Names only, so it holds for any kind of file.
class nameLookAlikes {
public:
	// "3 names end in .tmp and 1 holds .tmp elsewhere (notes.tmp.md); 6 names end in 0000-00-00.csv (0 for any digit)
	// and 1 holds its digits elsewhere (2026-04-01-totals.csv): name= or regex= picks ...", '' when no mark has a
	// look-alike.
	static std::string note(const Strings& paths);
	// The files passed over that end in a digit shape two or more matches end in.
	struct sameEnding {
		std::string shape;
		Strings paths;

		// "; 1 more file ends in 0000-00-00.csv (0 for any digit) as the matches do, and the name rule passed it over:
		// inbox/invoice 2026-01-22.csv", '' for none.
		std::string words() const;
	};
	static sameEnding endingAlike(const Strings& matched, const Strings& passedOver);
	// What a move or delete says it did. Of files taken together one may only hold the mark that all the others end in:
	// "notes.tmp.md only holds .tmp, where the other 3 end in it; deleted 4 files". Otherwise it is final
	// (ftReport::DONE).
	static std::string verdict(const std::string& change, const Strings& taken);
	// Whether a name ends in such a digit shape.
	static bool endsInShape(const std::string& name);
};

// A listing of files that differ in size or age, found with no size or age filter, gets read to pick some of them
// by eye, and the pick goes wrong near a limit; size= and older=/newer= pick them in the call, and the note says so.
class sizeAgeChoice {
public:
	// Both notes end so, by which the server knows them and says one a session.
	static constexpr const char* NOTE_END = " is how counts go wrong near a limit";

	// Each entry of the listing; only a regular file counts.
	void add(const struct stat& status);

	// For a search by these flags, '' when they choose by size or age already or no pick would matter.
	std::string note(const flagValues& flags) const;
	// The same for a listing, which selects by neither: ft_find does.
	std::string listingNote() const;

private:
	long long files = 0;
	long long size = 0;
	bool sizesDiffer = false;
	long long oldest = 0;
	long long newest = 0;

	bool isSpread() const;
};
