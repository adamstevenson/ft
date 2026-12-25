#include "mcpClient.h"

#include "fail.h"
#include "files.h"
#include "programAnswer.h"
#include "wallClock.h"

#include <algorithm>
#include <unistd.h>

mcpClient::mcpClient(startOptions options) : mcpClient({builtPrograms::path("ft-mcp")}, std::move(options)) {}

mcpClient::mcpClient(const Strings& command, startOptions options) : program(command, spokenTo(std::move(options))) {}

startOptions mcpClient::spokenTo(startOptions options) {
	options.isSpokenTo = true;
	return options;
}

std::string mcpClient::reply::rows() const {
	const std::size_t end = text.find('\n');
	if(end == std::string::npos) return "";
	return text.substr(end + 1);
}

mcpClient::reply mcpClient::replyOf(const Json& message) {
	const Json& result = message["result"];
	const Json& content = result["content"];
	if(content.size() == 0) return {"no answer", true};
	return {content.at(0)["text"].text(), result["isError"].truthy()};
}

mcpClient::reply mcpClient::callAlone(const std::string& tool, const Json& arguments, const startOptions& options) {
	return mcpClient(options).call(tool, arguments);
}

std::string mcpClient::line(const Json& id, const std::string& method, const Json& params) {
	Json::Style style = Json::PLAIN;
	style.replacesInvalid = true;
	const Json request = Json::object({{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}});
	return request.encoded(style).value_or("");
}

void mcpClient::ask(const std::string& tool, const Json& arguments) {
	lastId++;
	write(line(lastId, "tools/call", Json::object({{"name", tool}, {"arguments", arguments}})));
}

mcpClient::reply mcpClient::answer() {
	return replyOf(nextReply());
}

mcpClient::reply mcpClient::call(const std::string& tool, const Json& arguments) {
	ask(tool, arguments);
	return answer();
}

std::pair<mcpClient::reply, double> mcpClient::timed(const std::string& tool, const Json& arguments) {
	const double started = wallClock::preciseNow();
	const reply answered = call(tool, arguments);
	return {answered, wallClock::preciseNow() - started};
}

std::pair<mcpClient::reply, double> mcpClient::measured(const std::string& tool, const Json& arguments) {
	const double usedBefore = processorSeconds();
	const reply answered = call(tool, arguments);
	return {answered, processorSeconds() - usedBefore};
}

double mcpClient::processorSeconds() const {
	// After "pid (name) ": its own time in user and system mode, then that of the programs it waited for.
	constexpr std::size_t FIRST = 11;
	constexpr std::size_t COUNT = 4;
	const std::string stat = files::read("/proc/" + program.pidText() + "/stat").value_or("");
	const Strings fields = text::split(" ", stat.substr(std::min(stat.size(), stat.rfind(") ") + 2)));
	if(fields.size() < FIRST + COUNT) fail("the processor time of the server cannot be read");
	long long ticks = 0;
	for(std::size_t at = FIRST; at < FIRST + COUNT; at++) ticks += text::toInteger(fields[at]);
	return static_cast<double>(ticks) / static_cast<double>(::sysconf(_SC_CLK_TCK));
}

std::pair<mcpClient::reply, double> mcpClient::python(const std::string& code, int timeout) {
	const Json arguments = Json::list({"-c", code});
	return timed("ft_exec", Json::object({{"command", "python3"}, {"args", arguments}, {"timeout", timeout}}));
}

Strings mcpClient::notesOf(const std::string& tool, const Json& arguments, std::string_view words) {
	const std::string label = "note: ";
	Strings notes;
	for(const std::string& line : text::split("\n", call(tool, arguments).text)) {
		if(text::startsWith(line, label) && text::contains(line, words)) notes.push_back(line.substr(label.size()));
	}
	return notes;
}

Json mcpClient::request(const std::string& method, const Json& params) {
	lastId++;
	return exchange(line(lastId, method, params));
}

Json mcpClient::nextReply(double seconds) {
	const std::optional<std::string> received = program.line(seconds);
	if(!received) return nullptr;
	return Json::parse(*received).value;
}

void mcpClient::write(const std::string& line) {
	program.send(line + "\n");
}

Json mcpClient::exchange(const std::string& line) {
	write(line);
	return nextReply();
}

void mcpClient::cancel(int before) {
	write(Json::object({{"jsonrpc", "2.0"}, {"method", "notifications/cancelled"},
		{"params", Json::object({{"requestId", lastId - before}})}}).plain());
}

Strings mcpClient::toolNames() {
	Strings names;
	const Json reply = request("tools/list", Json::object());
	for(const Json& tool : reply["result"]["tools"].items()) names.push_back(tool["name"].text());
	return names;
}
