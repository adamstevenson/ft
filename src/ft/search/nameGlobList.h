#pragma once
#include "caseMisses.h"
#include "text.h"

#include <string>
#include <vector>

// The name or iname globs of a search, each piece as given remembering whether a name matched it. A piece
// that matched nothing while another matched is named after the verdict, since the answer otherwise reads
// as complete: a list mangled on its way in (a JSON object split at its commas) keeps one sound piece, and
// what that piece found looks like everything. A piece holding a quote is refused: JSON holds one, no file
// glob does.
class nameGlobList {
public:
	static nameGlobList exact(const std::string& spec);
	// The include globs of grep and ls, matched as name's are.
	static nameGlobList included(const std::string& spec);
	// Matched in any case, as find -iname matches: *.cr2 finds IMG.CR2 and img.Cr2 alike.
	static nameGlobList anyCase(const std::string& spec);

	bool isEmpty() const { return pieces.empty(); }
	Strings globs() const;
	// The pieces as given, comma-joined: "*.jpg,*.png".
	std::string given() const;
	// name="*.[cC][rR]2" for name *.cr2: the argument that selects in any case, for a parameter that has no
	// form matched in any case; '' when that would not select the names passed over.
	std::string foldedSelector() const;

	// Whether the name passes: any name when the list is empty, else one a piece matches. Each piece that
	// matches is remembered, for unmatchedWords().
	bool admits(const std::string& name);
	// The pieces that match the name once letter case is ignored, for a name admits() turned away; none for a
	// list matched in any case already.
	Strings piecesInAnyCase(const std::string& name) const;
	// Keeps the path, which these pieces match only in another case and every other criterion of the call admits.
	void passOver(const std::string& path, const Strings& matching) { missedByCase.add(path, matching); }
	const ::caseMisses& caseMisses() const { return missedByCase; }

	// "; iname *.png matched nothing" for the pieces no name matched while another piece did; '' otherwise.
	// When no piece matched, nothing was found, and the answer says that itself. A piece that matched names
	// in another case is left to the case note, which names them.
	std::string unmatchedWords() const;

private:
	struct piece {
		std::string given;
		Strings globs;
		bool hasMatched = false;
	};

	std::string param;
	int matchFlags;
	std::vector<piece> pieces;
	// The names the list turned away that it matches once letter case is ignored, for the note naming them.
	::caseMisses missedByCase;

	nameGlobList(const std::string& param, int matchFlags, const std::string& spec);
};
