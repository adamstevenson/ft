#pragma once
#include "blockStyle.h"
#include "syntaxCheck.h"

#include <string>
#include <string_view>

// The program that runs a format's scripts; program is '' for a format nothing here runs.
struct scriptRunner {
	std::string program = "";
	// The option that takes code in place of a file.
	std::string codeFlag = "";
	// A pattern for what gives code away as this language once it does not parse as PHP.
	std::string codeTell = "";
};

// Everything ft knows about one kind of file: a programming language, a markup or a settings format. A format says
// what it has, and has none of the rest. To add one, write its class and list it in fileFormats.
class fileFormat {
public:
	virtual ~fileFormat() = default;

	// How a file is known: by a path that says more than its extension; by the extension, in lower case and without the
	// dot; else by its path; and when its name has no extension, by the program its #! line names or by how its text
	// begins.
	virtual std::string narrowerPath() const { return ""; }
	virtual Strings extensions() const = 0;
	virtual std::string pathPattern() const { return ""; }
	virtual std::string shebang() const { return ""; }
	virtual bool isBegunBy(std::string_view) const { return false; }

	// Whether it is a program's source, which ft index reads.
	virtual bool isProgram() const { return false; }
	virtual const blockStyle& blocks() const;
	virtual const syntaxCheck& syntax() const;
	virtual scriptRunner runner() const { return {}; }

	// The pattern for a line that declares the name.
	std::string declarationOf(const std::string& name) const;
	// The pattern for the lines an outline lists.
	std::string outline() const;
	// Whether it holds passages of other formats between fences (fencedPassages), in which nothing is declared.
	virtual bool hasFences() const { return false; }

protected:
	// The patterns are written without delimiters, a ~ in them as \x7E; {name} stands for the declared name.
	virtual std::string declaration() const { return ""; }
	// What an outline lists: the lines that declare any name, unless the format says otherwise.
	virtual std::string outlined() const;
	// What a name looks like.
	virtual std::string nameShape() const { return "\\w+"; }
};
