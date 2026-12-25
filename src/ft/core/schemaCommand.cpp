#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "ftSchema.h"
#include "process.h"

namespace {
	Json toolNamed(const std::string& asked) {
		std::string wanted = asked;
		if(text::startsWith(wanted, "ft_")) wanted = wanted.substr(3);
		const Json tools = ftSchema::tools();
		for(const Json& tool : tools.items()) {
			if(tool["command"].text() == wanted) return tool;
		}
		fail("no MCP tool for '" + asked + "' — tools: " + text::join(", ", ftSchema::TOOL_ORDER));
	}

	class schemaCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::schema() {
	return std::make_unique<schemaCommand>();
}

std::string schemaCommand::name() const {
	return "schema";
}

std::string schemaCommand::summary() const {
	return "print the ft_* MCP tool table as JSON (the one source ftmcp serves)";
}

std::string schemaCommand::helpText() const {
	return "usage: ft schema [tool]\n\n"
		"Prints the ft_* MCP tools as JSON: name, description, inputSchema and the\n"
		"per-parameter CLI translation ftmcp uses. Every entry is derived from the\n"
		"command's spec(), the same structure that drives its flag parsing and its\n"
		"'ft help' options, so the CLI and the MCP face cannot drift. Name one tool\n"
		"(grep or ft_grep) to print just that one.\n";
}

Json schemaCommand::spec() const {
	return Json::object({
		{"tool", nullptr},
		{"description", "Print the MCP tool table as JSON."},
		{"params", Json::object({
			{"name", Json::object({{"type", "string"}, {"cli", "positional"},
				{"description", "One tool to print (grep or ft_grep); all tools by default"}})},
		})},
	});
}

int schemaCommand::run(const Strings& arguments) {
	const Strings asked = argParser::parseSpec(spec(), arguments).positional;
	if(asked.size() > 1) fail("usage: ft schema [tool]");
	Json printed;
	if(asked.size() == 1) {
		printed = toolNamed(asked[0]);
	} else {
		printed = ftSchema::tools();
	}
	console::out(printed.encoded(Json::PRETTY).value_or("") + "\n");
	return FT_OK;
}
