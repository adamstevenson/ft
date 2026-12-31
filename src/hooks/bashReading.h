#pragma once
#include "bashScanner.h"
#include "text.h"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// A command of the Bash tool with the calls, comments and here-docs that bash finds in it. A text that a shell in the
// command is given as commands, with -c '...' or as a here-doc, is read as well.
class bashReading {
public:
	// Options of a program: single letters, and names such as "--user".
	struct valuedOptions {
		std::string letters;
		Strings names;
	};

	explicit bashReading(const std::string& command);
	bashReading(const bashReading&) = delete;
	bashReading& operator=(const bashReading&) = delete;

	const std::vector<shellCall>& calls() const { return parts.calls; }
	const std::vector<hereDoc>& hereDocs() const { return parts.hereDocs; }
	const std::vector<textSpan>& comments() const { return parts.comments; }
	// Whether every place of it was understood, and every here-doc ends. What was not has no parts, or parts that are
	// not whole: nobody may leave those out of the command.
	bool isWhole() const { return parts.isWhole; }

	std::string_view textOf(textSpan span) const {
		return std::string_view(command).substr(span.start, span.end - span.start);
	}
	// A word of a call as it is written, '' for one there is not.
	std::string_view wordOf(const shellCall& call, std::size_t index) const;
	// The word in which this place of the text is, the number of the words for none.
	std::size_t wordAt(const shellCall& call, std::size_t offset) const;
	// The same words as bash hands them on, but with nothing expanded.
	Strings valuesOf(const shellCall& call) const;

	// The word that names the program that runs in the end, behind NAME=value and programs that run another, such as
	// sudo; '' for none, and for one that is longer than a path can be.
	std::string_view programWordOf(const shellCall& call) const;
	// "bash" for /bin/bash, as far as it is written without quotes.
	std::string programOf(const shellCall& call) const;
	// Whether it runs its input, or what follows -c, as commands.
	bool isShell(const shellCall& call) const;

	// The text behind -c, with its quotes, of each shell that the command itself calls and not a text in it.
	std::vector<textSpan> textsForShells() const;

	// The here-doc whose << is at the offset.
	std::optional<hereDoc> hereDocAt(std::size_t offset) const;

private:
	std::string command;
	bashParts parts;
	// How many calls there are outside of the texts for a shell and the here-docs. They come first.
	std::size_t outermostCalls = 0;
	std::unordered_map<std::size_t, std::size_t> hereDocsByOffset;

	void readInnerTexts(bashScanner& scanner);
	std::size_t shellTextIndex(const shellCall& call) const;
	void readShellWord(bashScanner& scanner, std::size_t callIndex) const;
	void readHereDocsOf(bashScanner& scanner, std::size_t callIndex) const;
	bool isInputRunByShell(const shellCall& call) const;
	std::size_t programIndexOf(const shellCall& call) const;
	std::size_t behindOptions(const shellCall& call, std::size_t index, const valuedOptions& valued) const;
};
