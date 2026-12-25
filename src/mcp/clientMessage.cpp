#include "clientMessage.h"

#include "javaScriptJson.h"
#include "jsonRpc.h"
#include "regex.h"

namespace {
	const std::string ID = R"re(~"id"\s*:\s*("(?:[^"\\]|\\.)*"|-?\d+)~)re";

	// The id of a line that is no JSON; null when several could be it, as an argument may be called id too.
	Json idIn(const std::string& line) {
		const std::vector<regex::match> ids = regex::all(ID, line);
		if(ids.size() != 1) return {};
		return Json::parse(ids[0][1]).value;
	}

	clientMessage messageOf(const Json& given) {
		clientMessage message;
		if(given.isObject()) {
			message.request = given;
		} else {
			message.failure = jsonRpc::error(nullptr, jsonRpc::INVALID_REQUEST,
				"invalid request: a message is one JSON object");
		}
		return message;
	}

	std::vector<clientMessage> messagesOf(const std::string& line) {
		const Json::Parsed content = javaScriptJson::parse(line);
		if(!content.isValid()) {
			clientMessage unread;
			unread.failure = jsonRpc::error(idIn(line), jsonRpc::PARSE_ERROR, "parse error: " + content.problem);
			return {unread};
		}
		if(!content.value.isList() || content.value.size() == 0) return {messageOf(content.value)};
		std::vector<clientMessage> messages;
		for(const Json& given : content.value.items()) messages.push_back(messageOf(given));
		return messages;
	}
}

std::vector<clientMessage> clientMessage::allIn(const std::string& line) {
	std::vector<clientMessage> messages = messagesOf(line);
	for(clientMessage& message : messages) message.isLarge = line.size() >= LARGE_LINE;
	return messages;
}

clientMessage clientMessage::of(const std::string& line) {
	return allIn(line).front();
}
