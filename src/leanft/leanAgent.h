#pragma once
#include "json.h"
#include "text.h"

#include <string>

// The agent file of lean-ft, made from the template lean-ft.md, which is built into the program.
struct leanAgent {
	// '' for the one the session has.
	std::string model;
	// Tools beside those of ft, for an agent that lists its tools.
	Strings otherTools;
	// Whether its tools: line is all the session gets. Without that line it keeps every tool it would have.
	bool listsOwnTools = false;
	// What a helper has of its own, as the session it works for keeps its settings: tools it does not get, and hooks in
	// the form of settings.json. Without hooks the file is no helper's.
	Strings deniedTools;
	Json hooks;

	// The ft tools on that line are those the server lists when it is asked, so one that is turned off is not among them.
	std::string rendered(const std::string& server) const;

	// Of an agent file: whether it has such a line, and its model.
	static bool listsTools(const std::string& rendered);
	static std::string modelOf(const std::string& rendered);
	// The hooks of a helper's file, null for another's; and such a file without all that makes it a helper's.
	static Json hooksOf(const std::string& rendered);
	static std::string withoutHelper(const std::string& rendered);
	// What the first hook of a helper's file runs after an edit, '' for none.
	static std::string checkCommandOf(const std::string& rendered);

private:
	// '' for a placeholder whose line is left out.
	std::string valueOf(const std::string& placeholder, const std::string& server) const;
};
