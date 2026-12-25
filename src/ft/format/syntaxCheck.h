#pragma once
#include "text.h"

#include <string>
#include <string_view>
#include <utility>

// Whether a file's content parses in its format.
class syntaxCheck {
public:
	virtual ~syntaxCheck() = default;

	// The content need not be in the file yet. '' when it parses, or when nothing here can tell.
	virtual std::string problemIn(const std::string& path, std::string_view content) const = 0;
};

class uncheckedSyntax : public syntaxCheck {
public:
	std::string problemIn(const std::string&, std::string_view) const override { return ""; }
};

class jsonSyntax : public syntaxCheck {
public:
	std::string problemIn(const std::string& path, std::string_view content) const override;
};

// JSON as editors and compilers take it for their settings: with comments and a comma after the last item.
class commentedJsonSyntax : public jsonSyntax {
public:
	std::string problemIn(const std::string& path, std::string_view content) const override;
};

// A program that is handed the file and refuses one that does not parse. It must only read the file, never run it, nor
// load code from the working folder: python3 needs -I for that.
class checkerProgram : public syntaxCheck {
public:
	struct facts {
		// The file's path goes last.
		Strings command;
		// What the program's words are led in with, '' when they name the language themselves.
		std::string label = "";
		// A pattern for the #! line of a script the program cannot read, though its extension says it could.
		std::string foreign = "";
		// A pattern for words that say the program cannot read this kind of file, not that the file is wrong.
		std::string unread = "";
		// How many of the program's lines tell what is wrong and where; the rest repeats it.
		std::size_t tellingLines = 3;
	};

	explicit checkerProgram(facts checker) : checker(std::move(checker)) {}

	std::string problemIn(const std::string& path, std::string_view content) const override;

private:
	facts checker;

	bool isForeign(std::string_view content) const;
	std::string problemOfCopy(const std::string& folder, const std::string& extension, std::string_view content) const;
	// The same once the content is written to the copy, which is there and empty.
	std::string problemWritten(const std::string& copy, std::string_view content) const;
	std::string refusalOf(const std::string& path) const;
};
