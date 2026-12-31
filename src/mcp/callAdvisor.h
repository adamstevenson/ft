#pragma once
#include "json.h"
#include "mcpTool.h"
#include "text.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// One observer of a session's tool calls. After each call that answered, the dispatcher asks every advisor for the
// notes that call earns (a better tool for what the session keeps doing, a fact about the file it read), adds them to
// the reply as "note: ..." lines, then lets each advisor remember the call. A note is paid for again on every later
// turn, so advice that stays the same is given once for a run of calls that earn it; a note with a new fact, such as a
// file's age, is given each time.
class callAdvisor {
public:
	virtual ~callAdvisor() = default;

	// Sees the call before it runs, for what only the state before it can tell.
	virtual void beforeCall(const std::string&, const Json&) {}
	// The notes this call earns, judged against the calls remembered so far.
	virtual Strings notesFor(const std::string& tool, const Json& arguments) = 0;
	// Adds the call to what later calls are judged against.
	virtual void remember(const std::string& tool, const Json& arguments) = 0;
	// Adds a call that was refused, whole or in part, with the answer that said so.
	virtual void rememberRefusal(const std::string&, const Json&, const std::string&) {}
	// Whether the notes change how the whole reply must be read, such as a file still being written, so they go before
	// it: a note after a long reply is read past.
	virtual bool leads() const { return false; }
	// Whether a note says there may be more to do, so the reply must not also say that nothing is left to check.
	virtual bool reopens() const { return false; }
	// Several calls may be answered at once. The dispatcher lets only one of them at a time ask an advisor or have it
	// remember, and holds that from the notes of a call until the call is remembered, so two calls do not both earn a note
	// given once. An advisor whose notes take long, as it walks folders or starts ft, answers true and guards its state
	// itself, so no other call waits for it.
	virtual bool guardsItself() const { return false; }
};

// The files this session's own ft calls wrote, and when. A file ft wrote a moment ago, and nothing has changed since,
// is not being written by someone else: a read of it is no poll, and its end is final. It says nothing itself: the
// readers' advisors ask it.
class writtenFiles : public callAdvisor {
public:
	Strings notesFor(const std::string& tool, const Json& arguments) override;
	void remember(const std::string& tool, const Json& arguments) override;
	// A batch refused in part has written the files its report lists.
	void rememberRefusal(const std::string& tool, const Json& arguments, const std::string& answer) override;
	// Whether ft's own write is the last change to the file. Only for advisors that do not guard themselves: they ask
	// while the dispatcher keeps other calls out.
	bool wroteLast(const std::string& file) const;

private:
	// When ft last wrote each file, by its resolved path.
	std::unordered_map<std::string, double> writtenAt;

	void stamp(const Json::List& files, const Json& arguments);
};

// Each advisor is known only to the .cpp that defines its function here.
namespace callAdvisors {
	using Made = std::unique_ptr<callAdvisor>;
	using Written = std::shared_ptr<const writtenFiles>;

	// Calls of one tool in a row that differ in a single argument are a loop written out by hand.
	Made repeatedCalls(const toolTable& tools);
	// A file read to its end again while something else writes it is a poll.
	Made pollingReads(const Written& written);
	// A file changed a moment ago may still be being written.
	Made liveFiles(const Written& written);
	// The same status call made again within seconds is a poll.
	Made repeatedPolls();
	// Two folders, or two archives, listed in one session are most often being compared.
	Made listedPairs();
	// A batch sent again after a refusal may leave out edits that were never made.
	Made refusedEdits();
	// Files moved or deleted by name, one after another, may leave one behind that is named like them.
	Made leftBehind();
}

// What the advisors read out of a call.
namespace calledWith {
	struct call {
		std::string tool;
		Json arguments;
	};

	// The call itself, or each step of an ft_pipe as a call of its own, with the pipe's base where it names none.
	std::vector<call> calls(const std::string& tool, const Json& arguments);
	// The reads of an ft_show call: a list or one alone, as they are or as JSON text.
	Json::List readsIn(const Json& arguments);
	// Each non-empty text of named resolved against the call's base, once each, so two calls naming one file the two ways
	// are seen to name the same file.
	Strings resolved(const Json::List& named, const Json& arguments);
	// A glob names no one file, so a call given one is not about any file it may match.
	bool isGlob(const std::string& path);
}
