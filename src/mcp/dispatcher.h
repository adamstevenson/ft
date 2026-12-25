#pragma once
#include "callAdvisor.h"
#include "json.h"
#include "mcpTool.h"
#include "standingAdvice.h"

#include <memory>
#include <string>
#include <vector>

// Answers one JSON-RPC message at a time against the tool table. One dispatcher serves the whole session, so an advisor
// sees every call of it.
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

	Json serverInfo(const Json& message) const;
	Json definitions() const;
	Json callTool(const Json& id, const Json& parameters);
	Json answerOf(const Json& id, const mcpTool& tool, Json arguments);
	std::string advised(const std::string& tool, const Json& arguments, std::string reply);
	Json withSessionBase(Json arguments) const;
};
