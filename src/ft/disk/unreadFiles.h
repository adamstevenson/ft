#pragma once
#include "text.h"

#include <string>

// The files ft hash was to read and could not, each with the reason, so that one of them does not end the answer on
// the others.
class unreadFiles {
public:
	void add(const std::string& path, const std::string& reason);

	// "; 2 files could not be read" after a verdict, '' for none.
	std::string clause() const;
	// "not hashed: a.key (Permission denied)", unless there is none.
	void writeNote() const;
	// "cannot read a.key: Permission denied", of the first, when there is no other file to answer on.
	std::string refusal() const { return "cannot read " + first; }

private:
	Strings described;
	std::string first;
};
