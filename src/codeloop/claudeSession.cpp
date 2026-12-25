#include "claudeSession.h"

#include "files.h"
#include "hook.h"
#include "interruption.h"
#include "javaScriptJson.h"
#include "jsonLine.h"

namespace {
	const Strings EDITS = text::split("|", hookPlace::FT_CHANGES);

	// Why the session cannot go on without its tools; '' for one that has them.
	std::string missingServer(const Json& start) {
		for(const Json& server : start["mcp_servers"].items()) {
			const bool isMissing = server["name"] == "ftmcp" && server["status"] == "failed";
			if(isMissing) return "ft-mcp did not start, so there are no tools";
		}
		return "";
	}

	bool isStart(const Json& event) {
		return event["type"] == "system" && event["subtype"] == "init";
	}
}

claudeSession::claudeSession(const claudeCommand& command, const std::string& temporary, transcript& log)
	: errorsPath(temporary + "/claude.errors"), log(log),
		claude([&] { return command.become(temporary); }, errorsPath) {}

claudeTurn claudeSession::ask(const std::string& message) {
	claudeTurn turn;
	turn.spent = spent;
	const bool isSent = claude.isStarted() && send(message);
	while(isSent) {
		const std::optional<std::string> line = claude.line();
		if(!line) break;
		const Json event = eventIn(*line);
		if(isStart(event)) turn.problem = missingServer(event);
		if(!turn.problem.empty()) return turn;
		count(event["message"], turn);
		if(event["type"] != "result") continue;
		close(event, turn);
		spent = turn.spent;
		return turn;
	}
	if(interruption::signal() != 0) {
		turn.came = claudeTurn::to::brokenOff;
	} else {
		turn.problem = reasonOfEnd();
	}
	return turn;
}

bool claudeSession::send(const std::string& message) {
	log.addOwn("send", Json::object({{"text", message}}));
	const Json content = Json::object({{"role", "user"}, {"content", message}});
	const Json line = Json::object({{"type", "user"}, {"message", content}});
	return claude.send(jsonLine(line) + "\n");
}

Json claudeSession::eventIn(const std::string& line) {
	const Json event = javaScriptJson::parse(line).value;
	if(event.isObject()) {
		log.addEvent(line);
	} else if(!text::trim(line).empty()) {
		log.addOwn("no event", Json::object({{"text", line}}));
	}
	return event;
}

void claudeSession::count(const Json& message, claudeTurn& turn) {
	for(const Json& block : message["content"].items()) {
		if(block["type"] == "tool_result" && block["is_error"].truthy()
			&& text::isOneOf(block["tool_use_id"].textView(), editsAsked)) turn.edits--;
		if(block["type"] != "tool_use") continue;
		turn.calls++;
		if(!text::isOneOf(block["name"].textView(), EDITS)) continue;
		turn.edits++;
		editsAsked.push_back(block["id"].text());
	}
}

// The cost in a result is that of the whole session, so one below the last is none.
void claudeSession::close(const Json& result, claudeTurn& turn) {
	const Json& cost = result["total_cost_usd"];
	turn.hasPrice = cost.isNumber() && cost.real() >= turn.spent;
	if(turn.hasPrice) turn.spent = cost.real();
	turn.answer = result["result"].text();
	const std::string kind = result["subtype"].text();
	if(kind == "error_max_budget_usd") {
		turn.came = claudeTurn::to::overBudget;
	} else if(kind == "success" && !result["is_error"].truthy()) {
		turn.came = claudeTurn::to::answered;
	} else {
		turn.problem = "Claude Code reports an error: " + turn.answer;
		if(turn.answer.empty()) turn.problem += text::join("; ", result["errors"].texts());
		if(turn.answer.empty() && result["errors"].size() == 0) turn.problem += kind;
	}
}

std::string claudeSession::reasonOfEnd() {
	if(!claude.isStarted()) return "Claude Code cannot be started: " + files::lastProblem();
	const process::ending ending = claude.end();
	std::string reason = "Claude Code ended before it was done, with exit code " + std::to_string(ending.exit);
	const std::string errors = text::trim(files::read(errorsPath).value_or(""));
	if(!errors.empty()) reason += ": " + text::split("\n", errors).back();
	return reason;
}
