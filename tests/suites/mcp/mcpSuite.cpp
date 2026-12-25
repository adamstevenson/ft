#include "mcpSuite.h"

#include "files.h"
#include "programAnswer.h"
#include "regex.h"
#include "testEnvironment.h"

#include <cstdlib>

namespace {
	// The folder of the test, which its state home lies in. It is not read from TMPDIR, which a test may change.
	std::string testRoot() {
		return files::folderOf(mcpSuite::stateHome());
	}

	Strings serverEnvironment(const mcpSuite::variableChanges& changes) {
		mcpSuite::variableChanges all = {{"FTMCP_RS_BINARY", mcpSuite::relayStub()},
			{"CLAUDE_JOB_DIR", mcpSuite::jobFolder()}};
		all.insert(all.end(), changes.begin(), changes.end());
		return testEnvironment::with(all);
	}
}

std::string mcpSuite::stateHome() {
	return process::environmentValue("XDG_STATE_HOME");
}

std::string mcpSuite::jobFolder() {
	return testRoot() + "/job";
}

std::string mcpSuite::relayStub() {
	const std::string path = testRoot() + "/relayStub";
	if(files::exists(path)) return path;
	files::write(path, "#!/bin/sh\nif [ \"$1\" = SLEEPY ]; then sleep 5; fi\necho \"relayed: $1\"\nexit 0\n");
	files::setMode(path, 0755);
	return path;
}

startOptions mcpSuite::serverOptions(const std::string& folder, const variableChanges& changes) {
	return {.folder = folder, .environment = serverEnvironment(changes)};
}

mcpClient::reply mcpSuite::callTool(const std::string& tool, const Json& arguments, const std::string& folder) {
	return mcpClient::callAlone(tool, arguments, serverOptions(folder));
}

mcpClient::reply mcpSuite::callPipe(const Json& steps, const std::string& base) {
	Json arguments = Json::object({{"steps", steps}});
	if(!base.empty()) arguments["base"] = base;
	return callTool("ft_pipe", arguments);
}

Json mcpSuite::session::message(std::size_t index) const {
	if(index >= lines.size()) return nullptr;
	return Json::parse(lines[index]).value;
}

mcpClient::reply mcpSuite::session::reply(std::size_t index) const {
	return toolReply(message(index));
}

mcpSuite::session mcpSuite::stdioSession(const Strings& lines, const std::string& folder) {
	const programAnswer answer = programAnswer::of({builtPrograms::path("ft-mcp")},
		{.input = text::join("\n", lines) + "\n", .folder = folder, .environment = serverEnvironment({})});
	return {text::split("\n", text::trimRight(answer.output, "\n")), answer.errors, answer.exit};
}

std::map<long long, Json> mcpSuite::converse(const std::vector<rpcRequest>& requests) {
	Strings lines = {mcpClient::line(0, "initialize")};
	for(const rpcRequest& request : requests) {
		lines.push_back(mcpClient::line(lines.size(), request.method, request.params));
	}
	std::map<long long, Json> byId;
	for(const std::string& line : stdioSession(lines).lines) {
		const Json reply = Json::parse(line).value;
		if(!reply["id"].isNull()) byId[reply["id"].integer()] = reply;
	}
	return byId;
}

std::string mcpSuite::callLine(const Json& id, const std::string& tool, const Json& arguments) {
	return mcpClient::line(id, "tools/call", Json::object({{"name", tool}, {"arguments", arguments}}));
}

mcpClient::reply mcpSuite::toolReply(const Json& message) {
	const Json& content = message["result"]["content"];
	if(content.size() == 0) return {"", true};
	return {content.at(0)["text"].text(), message["result"]["isError"].truthy()};
}

std::string mcpSuite::afterVerdict(const std::string& text) {
	return mcpClient::reply{text, false}.rows();
}

std::string mcpSuite::lastStepText(const std::string& text) {
	return text::join("\n", regex::dropped("~^(# |steps\\[\\d+\\] |note: )~", text::split("\n", text)));
}

std::string mcpSuite::committedRepository(testCase& test, const std::string& cart) {
	const std::string repository = test.newFolder();
	test.write(repository + "/cart.php", cart);
	const programAnswer made = programAnswer::ofShell("git init -q && git add cart.php"
		" && git -c user.email=t@example.com -c user.name=tester commit -q -m \"Add the cart\"", {.folder = repository});
	if(made.exit != 0) test.stop("cannot make a repository: " + made.all());
	return repository;
}
