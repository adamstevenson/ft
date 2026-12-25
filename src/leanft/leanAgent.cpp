#include "leanAgent.h"

#include "fail.h"
#include "process.h"

#include <algorithm>

namespace {
	// lean-ft.md as a string literal, which the Makefile writes.
	constexpr char TEMPLATE[] =
#include "leanFtTemplate.inc"
		;
	const std::string MODEL_LINE = "model: ";
	const std::string TOOLS_LINE = "tools: ";
	const std::string DENIED_LINE = "disallowedTools: ";
	const std::string HOOKS_LINE = "hooks: ";
	const std::string END_OF_HEAD = "---";

	Strings toolsOf(const std::string& server) {
		if(server.empty()) {
			fail("leanft: --ft-only lists the tools of ft-mcp, which is neither on PATH nor beside leanft");
		}
		const std::string request = R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})";
		const process::result ran = process::run({.command = {server}, .input = request + "\n"});
		const Json answer = Json::parse(ran.output).value;
		Strings names;
		for(const Json& tool : answer["result"]["tools"].items()) names.push_back("mcp__ftmcp__" + tool["name"].text());
		if(names.empty()) fail(text::trimRight("leanft: " + server + " lists no tools\n" + ran.errors));
		return names;
	}

	// The first line of an agent file that begins so, without its beginning; nothing for a file that has none.
	std::optional<std::string> lineOf(const std::string& rendered, const std::string& beginning) {
		const Strings lines = text::split("\n", rendered);
		const auto found = std::ranges::find_if(lines,
			[&](const std::string& line) { return text::startsWith(line, beginning); });
		if(found == lines.end()) return std::nullopt;
		return found->substr(beginning.size());
	}
}

std::string leanAgent::rendered(const std::string& server) const {
	Strings lines;
	for(const std::string& line : text::split("\n", TEMPLATE)) {
		const std::size_t start = line.find("{{");
		if(start == std::string::npos) {
			lines.push_back(line);
			continue;
		}
		const std::string value = valueOf(line.substr(start), server);
		if(!value.empty()) lines.push_back(line.substr(0, start) + value);
	}
	return text::join("\n", lines);
}

std::string leanAgent::valueOf(const std::string& placeholder, const std::string& server) const {
	if(placeholder == "{{model}}") return model;
	if(placeholder == "{{denied}}") return text::join(", ", deniedTools);
	if(placeholder == "{{tools}}" && listsOwnTools) {
		Strings tools = toolsOf(server);
		tools.insert(tools.end(), otherTools.begin(), otherTools.end());
		return text::join(", ", tools);
	}
	if(placeholder == "{{hooks}}" && !hooks.isNull()) {
		// JSON on one line is YAML too.
		const std::string written = hooks.plain();
		if(written.empty()) fail("leanft: the check holds text that is not UTF-8");
		return written;
	}
	return "";
}

bool leanAgent::listsTools(const std::string& rendered) {
	return lineOf(rendered, TOOLS_LINE).has_value();
}

std::string leanAgent::modelOf(const std::string& rendered) {
	return lineOf(rendered, MODEL_LINE).value_or("");
}

Json leanAgent::hooksOf(const std::string& rendered) {
	return Json::parse(lineOf(rendered, HOOKS_LINE).value_or("")).value;
}

std::string leanAgent::withoutHelper(const std::string& rendered) {
	Strings kept;
	int bounds = 0;
	for(const std::string& line : text::split("\n", rendered)) {
		if(line == END_OF_HEAD) bounds++;
		const bool isOfHelper = text::startsWith(line, DENIED_LINE) || text::startsWith(line, HOOKS_LINE);
		if(bounds != 1 || !isOfHelper) kept.push_back(line);
	}
	return text::join("\n", kept);
}

std::string leanAgent::checkCommandOf(const std::string& rendered) {
	const Json hooks = hooksOf(rendered);
	return hooks["PostToolUse"].at(0)["hooks"].at(0)["command"].text();
}
