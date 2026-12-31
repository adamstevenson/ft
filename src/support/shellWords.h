#pragma once
#include "text.h"

#include <string>

// A command line written as one text, split the way a POSIX shell splits it: at spaces, quotes and backslashes taken
// off, and a # that begins a word starts a comment. Nothing is expanded or run; what only a shell could carry out is
// named instead.
struct shellWords {
	Strings words;
	// The first operator outside quotes or expansion outside single ones ("|", "&&", "$", "a line break"), '' for none.
	// $'x' and $"x" count as one with a $.
	std::string syntax;
	// Those with *, ? or [ outside quotes, and those that begin with a ~ outside them. They are no syntax, since many a
	// program takes a pattern itself, and a word no file matches a shell hands on as it is.
	Strings patterns;
	bool isClosed = true;

	// In a word that begins with one of verbatim, an operator or a $ is a character like any other.
	static shellWords of(const std::string& line, const Strings& verbatim = {});
	// Whether the words are the whole command: no shell syntax, and every quote closed.
	bool isPlain() const { return syntax.empty() && isClosed; }
	// "it holds shell syntax (|)", "it leaves a quote open"; '' for a plain line.
	std::string problem() const;
	// The first word a shell in that folder would put paths in the place of, '' for none.
	std::string expandedIn(const std::string& folder) const;
};
