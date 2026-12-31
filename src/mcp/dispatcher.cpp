#include "dispatcher.h"

#include "alikeBlocks.h"
#include "callCancel.h"
#include "fail.h"
#include "ftReport.h"
#include "givenValue.h"
#include "jsonRpc.h"
#include "outputFilter.h"
#include "pastedJson.h"
#include "process.h"
#include "programVersion.h"
#include "replyBudget.h"
#include "toolParameters.h"
#include "wording.h"

namespace {
	// The most a refusal shows of a value it refuses.
	constexpr std::size_t VALUE_CLIP = 120;

	Json toolReply(const Json& id, const std::string& text, bool isError) {
		const Json content = Json::object({{"type", "text"}, {"text", text}});
		return jsonRpc::result(id, Json::object({{"content", Json::list({content})}, {"isError", isError}}));
	}

	// The versions of the protocol this server speaks, the oldest first: what it uses of it reads the same in each.
	const Strings VERSIONS = {"2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25"};

	// The version the session runs by: the client's when the server speaks it, else the newest the server speaks, which
	// the client may accept or leave. A client that names none is taken for one of the first.
	std::string spokenVersion(const Json& asked) {
		if(asked.isNull()) return VERSIONS.front();
		if(asked.isText() && text::isOneOf(asked.text(), VERSIONS)) return asked.text();
		return VERSIONS.back();
	}

	ftResult refused(const std::string& message) {
		ftResult result;
		result.body = message;
		result.refusal = message;
		result.isRefused = true;
		return result;
	}

	// The result's text, cut to what a reply holds. A cut makes the result anew without the note on folded blocks, so
	// that is added after it, in room held back for it.
	std::string fittedText(const ftResult& result) {
		ftResult explained = result;
		alikeBlocks::explainIn(explained);
		const std::string whole = explained.text();
		if(whole.size() <= replyBudget::BYTES) return whole;
		const std::size_t noteBytes = whole.size() - result.text().size();
		ftResult fitted = replyBudget::fitted(result, replyBudget::BYTES - noteBytes);
		alikeBlocks::explainIn(fitted);
		return fitted.text();
	}

	// Runs one part of an advisor's work, which may start ft and fail. The call has its answer by then, so a failure
	// costs no more than the advice. All of it fails once the client has taken the call back, which is no news.
	void advise(const std::function<void()>& work) {
		const std::optional<ftError> failure = failureOf(work);
		if(!failure || callCancel::isAsked()) return;
		console::err("ft-mcp: the advice on a call failed: " + failure->message + "\n");
	}
}

dispatcher::dispatcher(toolTable served, std::string instructions, std::string defaultBase)
	: tools(std::move(served)), instructions(std::move(instructions)), defaultBase(std::move(defaultBase)) {
	const std::shared_ptr<writtenFiles> written = std::make_shared<writtenFiles>();
	advisors = {callAdvisors::repeatedCalls(tools), written, callAdvisors::pollingReads(written),
		callAdvisors::liveFiles(written), callAdvisors::repeatedPolls(), callAdvisors::listedPairs(),
		callAdvisors::refusedEdits(), callAdvisors::leftBehind()};
}

Json dispatcher::reply(const Json& message) {
	const Json& id = message["id"];
	const std::string method = message["method"].text();
	if(method == "initialize") return jsonRpc::result(id, serverInfo(message));
	if(method == "ping") return jsonRpc::result(id, Json::object());
	if(method == "tools/list") return jsonRpc::result(id, Json::object({{"tools", definitions()}}));
	if(method == "tools/call") return callTool(id, message["params"]);
	return jsonRpc::error(id, jsonRpc::METHOD_NOT_FOUND, "method not found: " + method);
}

Json dispatcher::serverInfo(const Json& message) const {
	return Json::object({
		{"protocolVersion", spokenVersion(message["params"]["protocolVersion"])},
		{"capabilities", Json::object({{"tools", Json::object()}})},
		{"serverInfo", Json::object({{"name", "ftmcp"}, {"version", programVersion::text()}})},
		{"instructions", instructions},
	});
}

Json dispatcher::definitions() const {
	Json listed = Json::list();
	for(const std::shared_ptr<const mcpTool>& tool : tools) {
		Json definition = Json::object({{"name", tool->name}, {"description", tool->description},
			{"inputSchema", outputFilter::servedSchema(*tool)}});
		if(tool->isAlwaysLoaded) definition["_meta"] = Json::object({{"anthropic/alwaysLoad", true}});
		listed.push(definition);
	}
	return listed;
}

Json dispatcher::callTool(const Json& id, const Json& parameters) {
	const std::string name = parameters["name"].text();
	const Json arguments = pastedJson::orDecoded(parameters["arguments"]);
	// PHP writes an object without fields as an empty list.
	const bool isEmpty = arguments.isNull() || (arguments.isList() && arguments.size() == 0);
	if(!arguments.isObject() && !isEmpty) {
		return toolReply(id, "nothing ran: arguments must be an object of the tool's parameters, not "
			+ utf8Text::clipped(arguments.plain(), VALUE_CLIP), true);
	}
	for(const std::shared_ptr<const mcpTool>& tool : tools) {
		if(tool->name == name) return answerOf(id, *tool, withSessionBase(arguments));
	}
	return toolReply(id, "unknown tool: " + name, true);
}

// A call that names no base gets the session's folder, and a relative one is under it, for every tool alike.
Json dispatcher::withSessionBase(Json arguments) const {
	if(!defaultBase.empty()) givenValue::lendBase(arguments, Json::object({{"base", defaultBase}}));
	return arguments;
}

Json dispatcher::answerOf(const Json& id, const mcpTool& tool, Json arguments) {
	std::string filter;
	if(outputFilter::appliesTo(tool) && arguments.has(outputFilter::PARAMETER)) {
		const Json given = std::as_const(arguments)[outputFilter::PARAMETER];
		// Null is not given, as for any other parameter.
		if(!given.isNull()) {
			const std::string refusal = outputFilter::refusal(given);
			if(!refusal.empty()) return toolReply(id, refusal, true);
			filter = given.text();
		}
		arguments.fields().erase(outputFilter::PARAMETER);
	}
	const toolParameters parameters(tool);
	const toolParameters::reading read = parameters.named(arguments);
	// A call made before its tool's schema was loaded guesses parameter names (query for ft_json's path). Ignored,
	// a guess runs a different call whose answer looks like the one asked for; refused, the reply names the real
	// parameters, and Claude Code adds the schema to it.
	if(!read.unknown.empty()) return toolReply(id, parameters.refusal(read.unknown), true);
	if(!read.problem.empty()) return toolReply(id, tool.name + ": " + read.problem + ", so nothing ran", true);
	const Json& call = read.arguments;
	// The call as the advisors see it: with another filter it is another call, and one they advise keeps the filter.
	Json asked = call;
	if(!filter.empty()) asked[outputFilter::PARAMETER] = filter;
	std::string readings;
	for(const std::string& note : read.notes) readings += std::string("\n") + ftResult::NOTE_PREFIX + note;
	for(const std::shared_ptr<callAdvisor>& advisor : advisors) {
		const std::unique_lock<std::mutex> held = heldFor(*advisor);
		advise([&]() { advisor->beforeCall(tool.name, asked); });
	}
	ftResult result;
	std::string answer;
	const std::optional<ftError> failure = failureOf([&]() {
		result = tool.answer(call);
		if(filter.empty()) {
			// A call of ft_show for one file is the way to its lines as they are, as an edit needs them; a pipe folds them.
			const bool isOneFile = tool.name == "ft_show" && !result.source.empty();
			if(!isOneFile) alikeBlocks::foldIn(result, mcpTool::stepName(tool.name));
			answer = fittedText(result);
		} else {
			answer = outputFilter::replyOf(result, filter, tool.parameters());
		}
	});
	if(failure) {
		result = refused(parameters.withoutUsage(failure->message));
		answer = replyBudget::fitted(result).text();
	}
	if(result.refusal.empty()) return toolReply(id, advised(tool.name, asked, withAdviceOnce(answer) + readings), false);
	return toolReply(id, answer + readings + notesOnRefusal(tool.name, asked, result), result.isRefused);
}

// Each advisor remembers the refusal first, as only that tells it which part of the call was done. All the notes come
// after the reply, whose first line has to stay the one that says a part was refused.
std::string dispatcher::notesOnRefusal(const std::string& tool, const Json& arguments, const ftResult& result) {
	std::string lines;
	for(const std::shared_ptr<callAdvisor>& advisor : advisors) {
		const std::unique_lock<std::mutex> held = heldFor(*advisor);
		advise([&]() { advisor->rememberRefusal(tool, arguments, result.refusal); });
		if(result.isRefused) continue;
		Strings notes;
		advise([&]() { notes = advisor->notesFor(tool, arguments); });
		for(const std::string& note : notes) lines += std::string("\n") + ftResult::NOTE_PREFIX + note;
	}
	return lines;
}

// The reply with the advisors' notes on a call that answered, those of a leading advisor before it and the rest
// after it. Each advisor remembers the call before another call may ask it.
std::string dispatcher::advised(const std::string& tool, const Json& arguments, std::string reply) {
	std::string leading;
	for(const std::shared_ptr<callAdvisor>& advisor : advisors) {
		const std::unique_lock<std::mutex> held = heldFor(*advisor);
		Strings notes;
		advise([&]() { notes = advisor->notesFor(tool, arguments); });
		if(advisor->reopens() && !notes.empty()) reply = text::replace(ftReport::DONE, "", reply);
		for(const std::string& note : notes) {
			if(advisor->leads()) {
				leading += ftResult::NOTE_PREFIX + note + "\n";
			} else {
				reply += std::string("\n") + ftResult::NOTE_PREFIX + note;
			}
		}
		advise([&]() { advisor->remember(tool, arguments); });
	}
	return leading + reply;
}

std::string dispatcher::withAdviceOnce(const std::string& reply) {
	const std::lock_guard<std::mutex> lock(advising);
	return advice.saidOnce(reply);
}

std::unique_lock<std::mutex> dispatcher::heldFor(const callAdvisor& advisor) {
	std::unique_lock<std::mutex> held(advising, std::defer_lock);
	if(!advisor.guardsItself()) held.lock();
	return held;
}
