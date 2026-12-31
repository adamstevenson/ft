#include "mcpCalls.h"

#include "files.h"
#include "regex.h"

Json mcpCalls::step(const std::string& tool, const Json::Object& fields) {
	return Json::object({{"tool", tool}}).with(fields);
}

Json mcpCalls::tallyOf(const std::string& pattern) {
	return step("tally", {{"pipe", "text"}, {"pattern", pattern}});
}

bool mcpCalls::hasStatistic(const std::string& text, const std::string& name, long long value) {
	return regex::matches("~^" + name + "\\s+" + std::to_string(value) + "$~m", text);
}

bool mcpCalls::hasTally(const std::string& text, long long count, const std::string& value) {
	return regex::matches("~^\\s+" + std::to_string(count) + "  " + regex::quoted(value) + "$~m", text);
}

std::string mcpCalls::firstLineOf(const mcpClient::reply& reply) {
	return text::split("\n", reply.text)[0];
}

Strings mcpCalls::sessionTexts(const std::vector<toolCall>& calls, const std::string& folder) {
	mcpClient server(mcpSuite::serverOptions(folder));
	server.request("initialize", Json::object());
	Strings texts;
	// Each is sent after the reply to the one before, as calls sent together run side by side.
	for(const toolCall& call : calls) {
		const Json message = server.request("tools/call",
			Json::object({{"name", call.tool}, {"arguments", call.arguments}}));
		if(message["result"]["content"].size() > 0) texts.push_back(mcpSuite::toolReply(message).text);
	}
	return texts;
}

std::string mcpCalls::textAt(const Strings& texts, std::size_t index) {
	if(index >= texts.size()) return "";
	return texts[index];
}

std::string mcpCalls::shown(const Strings& texts) {
	return Json(texts).plain();
}

mcpCalls::basedTools::basedTools(const testCase& test)
	: baseFolder(test.folder()), folderAbove(files::folderOf(test.folder())) {}

mcpClient::reply mcpCalls::basedTools::call(const std::string& tool, const Json::Object& arguments) const {
	return mcpSuite::callTool(tool, Json::object({{"base", baseFolder}}).with(arguments), folderAbove);
}

mcpClient::reply mcpCalls::basedTools::pipe(std::initializer_list<Json> steps) const {
	return call("ft_pipe", {{"steps", Json::list(steps)}});
}

startOptions mcpCalls::basedTools::options() const {
	return mcpSuite::serverOptions(folderAbove);
}
