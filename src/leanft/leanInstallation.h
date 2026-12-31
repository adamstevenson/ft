#pragma once
#include "claudeFolder.h"
#include "claudeSettings.h"
#include "json.h"
#include "text.h"

#include <optional>
#include <string>

// What the person has chosen for leanft, kept from one call to the next.
struct leanChoices {
	// '' for the model a session has.
	std::string model;
	// A file of the project or a command line.
	std::string check;
	// Tools beside those of ft, for the agent and the allowed ones.
	Strings tools;
	// The agent lists its tools, and the session gets no others.
	bool isFtOnly = false;
	// The check runs in the kernel's sandbox, whatever its language.
	bool isSandboxed = false;
};

// All that leanft has in one of Claude Code's folders: its entries in settings.json, the file of its agent, and
// leanft.json, which holds the choices and what turning off has to take out again. Changes are only written by save().
class leanInstallation {
public:
	static constexpr const char* AGENT = "lean-ft";

	explicit leanInstallation(const claudeFolder& folder);

	const claudeFolder folder;
	claudeSettings settings;
	leanChoices choices;

	std::string agentPath() const { return folder.path + "/agents/" + AGENT + ".md"; }
	// The agent's file as it is, or as it will be; nothing for none.
	const std::optional<std::string>& agentFile() const { return agentText; }
	// The text is leanft's own; its hash tells later whether the user has changed the file since.
	void setAgentFile(const std::optional<std::string>& text);
	// Whether that file is a helper's, which Claude hands work to.
	bool hasHelper() const;
	// A session runs as the agent, or again as the one that was there before.
	bool isAgentNamed() const { return settings.agent() == AGENT; }
	void nameAgent();
	void unnameAgent();

	// Adds permissions and remembers which of them were not there before. Those are what the two below take out, all of
	// them or these alone.
	void permit(const std::string& kind, const Strings& entries);
	void takeOut(const std::string& kind, const Strings& entries);
	void takeOutAll(const std::string& kind);

	// Whether turning off has something to take out again, or an agent to bring back.
	bool holdsAdditions() const;

	// The leanft that wrote the agent's file, the permissions and the record, '' when nothing tells. A record of the
	// first version names none; that is then the one the hooks call.
	std::string writer() const;

	// Leaves nothing of leanft's own behind.
	void forget();
	// The record is another program's, and save() leaves it as it is.
	void leaveRecord();
	bool hasChanged() const;
	bool hasAgentFileChanged() const { return agentText != agentTextBefore; }
	// Whether the agent's file is not as leanft wrote it, and is about to be replaced or removed.
	bool losesOwnAgentText() const;

	// Where the copies are of what save() replaced or removed, '' for none.
	struct copies {
		std::string settings;
		std::string agent;
	};
	copies save() const;

private:
	std::optional<std::string> agentText;
	std::optional<std::string> agentTextBefore;
	Json record;
	Json recordBefore;
	// The hook that runs the check, as it was at first.
	std::string checkCommandBefore;
	bool isForgotten = false;
	bool isRecordLeft = false;

	std::string recordPath() const { return folder.path + "/leanft.json"; }
	Json wholeRecord() const;
};

// How leanft's hooks are known in the settings: by the commands of this program, and by the PHP scripts that did the
// same in its first version.
namespace leanHooks {
	inline const Strings AUTO_CHECK = {" hook autoCheck", "loop-cc-hook.php"};
	inline const Strings DONE_GATE = {" hook doneGate", "loop-cc-stop-hook.php"};
	// Stands before the check in such a command.
	inline const std::string SANDBOX = "--sandbox";

	// What such a command has to do with either hook.
	hookUse useIn(const std::string& command);
	// The words that run the hook in it, the last of which is the check. The default check for a command without one.
	Strings wordsOf(const std::string& command);
}
