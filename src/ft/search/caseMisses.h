#pragma once
#include "orderedMap.h"
#include "text.h"

#include <functional>
#include <string>

// The names a case-sensitive glob passed over that it matches once letter case is ignored, and the one note
// every tool gives about them. Measured: name="*.cr2" found 1 photo of 4, and nothing in the answer showed
// the 3 named .CR2. A tool keeps only the names every other criterion of its call admits, so the count is
// what the call in any case would gain.
// A path glob whose brackets are part of a file's name is read so, and passes over what it matches as a set of
// characters: b[1]* takes b[1].txt and not b1.txt. Those names are kept here too, and told apart in the note.
class caseMisses {
public:
	void add(const std::string& path, const Strings& globs);
	// Keeps the names other kept as well.
	void absorb(const caseMisses& other);
	// The globs, as given, that matched a name kept.
	Strings globs() const;
	// The names kept that keep accepts: rm and mv by rule keep those in the folders they select from.
	caseMisses kept(const std::function<bool(const std::string&)>& keep) const;

	// "3 more files match *.cr2 if case is ignored: raw/A.CR2, raw/B.CR2, raw/C.Cr2; iname="*.cr2" selects
	// them", selector being the argument that selects them, or '' for none; '' when no name was kept.
	std::string words(const std::string& selector) const;
	// The words as a note after a verdict.
	void writeNote(const std::string& selector) const;
	// The words as a clause of a sentence that is the whole answer, as a noResult is.
	std::string clause(const std::string& selector) const;

	// The glob with each letter written as a bracket of both its cases, and those of a bracket expression in both:
	// *.cr2 is *.[cC][rR]2 and [a-c]* is [a-cA-C]*, the glob in any case for a parameter that has no form matched in
	// any case.
	static std::string foldedGlob(const std::string& glob);
	// Whether that selects the names kept, as it does not where an expression cannot be written in both cases.
	bool areTakenByFoldedGlobs() const;

private:
	// path => the globs, as given, that match it in any case.
	orderedMap<std::string, Strings> paths;

	// "3 more files match *.cr2 if case is ignored: raw/A.CR2, raw/B.CR2, raw/C.Cr2".
	std::string listed(const std::string& condition) const;
	std::string counted() const;
};
