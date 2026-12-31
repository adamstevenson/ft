#pragma once
#include "callAdvisor.h"
#include "json.h"
#include "mcpTool.h"
#include "standingAdvice.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

// Answers one JSON-RPC message at a time against the tool table. One dispatcher serves the whole session, so an advisor
// sees every call of it. Several threads may ask for a reply at once: what lasts longer than a call is guarded, and no
// call waits for another's tool.
class dispatcher {
public:
	// The instructions are what initialize hands the client for its system prompt. defaultBase is the base a call gets
	// when it names none: the server's own folder, which is the session's; '' when it is unknown.
	dispatcher(toolTable tools, std::string instructions, std::string defaultBase);

	// The reply to a message with an id. One without is a notification, answered by nobody.
	Json reply(const Json& message);

private:
	toolTable tools;
	std::string instructions;
	std::string defaultBase;
	std::vector<std::shared_ptr<callAdvisor>> advisors;
	standingAdvice advice;
	// Held while an advisor that does not guard itself is asked or remembers, and while advice is looked through; never
	// while a tool answers.
	std::mutex advising;

	Json serverInfo(const Json& message) const;
	Json definitions() const;
	Json callTool(const Json& id, const Json& parameters);
	Json answerOf(const Json& id, const mcpTool& tool, Json arguments);
	std::string advised(const std::string& tool, const Json& arguments, std::string reply);
	// Has the advisors remember a call refused in whole or in part. For one refused in part, the lines of their notes on
	// what it did, each after a line end; '' for one refused whole.
	std::string notesOnRefusal(const std::string& tool, const Json& arguments, const ftResult& result);
	// The reply less the advice this session was already given.
	std::string withAdviceOnce(const std::string& reply);
	// Keeps other calls away from the advisor as long as it lives; holds nothing for one that guards itself.
	std::unique_lock<std::mutex> heldFor(const callAdvisor& advisor);
	Json withSessionBase(Json arguments) const;
};
