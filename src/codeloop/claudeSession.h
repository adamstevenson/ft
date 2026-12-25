#pragma once
#include "claudeCommand.h"
#include "json.h"
#include "spokenProcess.h"
#include "transcript.h"

#include <string>

// What came of one message to the model.
struct claudeTurn {
	enum class to {
		// The model has answered and is done with the message.
		answered,
		// Claude Code stopped it at the cost it was given as its limit.
		overBudget,
		// Claude Code reports an error, or was gone before it was done.
		failed,
		// This program was asked to end.
		brokenOff,
	};
	to came = to::failed;
	std::string answer;
	// Of a turn that failed.
	std::string problem;
	// What the session has cost up to here, in dollars. A turn that has no price, as it did not come to its end, is not
	// in it.
	double spent = 0;
	bool hasPrice = false;
	int calls = 0;
	int edits = 0;
};

// One process of Claude Code, held open for all turns of a run. It works through a message by itself, with its tools
// and the tests after each edit.
class claudeSession {
public:
	// The folder is for its temporary files. All three have to outlive it.
	claudeSession(const claudeCommand& command, const std::string& temporary, transcript& log);
	claudeTurn ask(const std::string& message);

private:
	std::string errorsPath;
	transcript& log;
	spokenProcess claude;
	double spent = 0;
	// The ids of the calls that asked for an edit.
	Strings editsAsked;

	bool send(const std::string& message);
	// The event in a line, null for a line that is none.
	Json eventIn(const std::string& line);
	// Counts the calls in a message of the model, and takes back an edit that the answer to it refuses.
	void count(const Json& message, claudeTurn& turn);
	static void close(const Json& result, claudeTurn& turn);
	// Why there will be no more events.
	std::string reasonOfEnd();
};
