// Each tool turned off by itself: it is not listed, cannot be called or named as a step, and nothing the server says
// about the others speaks of it.
#include "regex.h"
#include "servedInstructions.h"
#include "settingsSuite.h"
#include "toolGroups.h"

#include <algorithm>

namespace {
	using settingsSuite::offer;

	Json stepOf(const std::string& tool) {
		return Json::object({{"tool", tool}});
	}

	// The tools that run steps, each with a call that has this one as its step.
	std::vector<std::pair<std::string, Json>> callsWithStep(const std::string& tool) {
		return {{"pipe", Json::object({{"steps", Json::list({stepOf(tool)})}})},
			{"each", Json::object({{"step", stepOf(tool)}, {"items", Json::list({"x"})}})},
			{"retry", Json::object({{"step", stepOf(tool)}, {"timeout", 1}})}};
	}

	// The tools ft_pipe lists: those whose parameters it gives, those that are no step, and those it says take text.
	Strings toolsInPipe(const std::string& description) {
		Strings named;
		for(const regex::match& found : regex::all("~[ :](\\w+)\\([^)]*\\)~", description)) named.push_back(found[1]);
		for(const std::string lead : {"Not steps: ", "as content to "}) {
			const std::optional<regex::match> found = regex::first("~" + lead + "([\\w, ]+)~", description);
			if(!found) continue;
			const Strings listed = text::split(", ", (*found)[1]);
			named.insert(named.end(), listed.begin(), listed.end());
		}
		return named;
	}

	void withoutTool(testCase& test, const std::string& tool) {
		const std::string name = "ft_" + tool;
		settingsSuite::use(test, settingsSuite::off({name}));
		mcpClient server;
		const offer offered = offer::of(server);
		test.same("every tool but " + name + " is served", offered.names(), settingsSuite::allBut({tool}));
		const Strings places = offered.placesNaming(tool);
		test.check("no text of the server names " + name, places.empty(), text::join(", ", places));
		test.check("ft_pipe lists it nowhere", !text::isOneOf(tool, toolsInPipe(offered.descriptionOf("ft_pipe"))),
			offered.descriptionOf("ft_pipe"));
		test.check("the instructions fit what Claude Code keeps",
			!offered.instructions.empty() && offered.instructions.size() < servedInstructions::MOST_CHARACTERS,
			offered.instructions);

		const mcpClient::reply called = server.call(name, Json::object());
		test.same("a call of it is refused as one of a tool that does not exist", called.text, "unknown tool: " + name);
		for(const auto& [runner, arguments] : callsWithStep(tool)) {
			if(runner == tool) continue;
			const mcpClient::reply run = server.call("ft_" + runner, arguments);
			test.check("ft_" + runner + " refuses it as a step", run.isError, run.text);
		}
	}

	std::vector<listedTest> testPerTool() {
		std::vector<listedTest> tests;
		for(const std::string& tool : toolGroups::toolNames()) {
			tests.push_back({"without ft_" + tool, [tool](testCase& test) { withoutTool(test, tool); }});
		}
		return tests;
	}

	// Shows that what refuses a step above is that its tool is off, and that the tests above find a name that is there.
	void withEveryTool(testCase& test) {
		settingsSuite::use(test, settingsSuite::off({}));
		mcpClient server;
		const offer offered = offer::of(server);
		test.same("every tool is served", offered.names(), settingsSuite::allBut({}));
		const Strings inPipe = toolsInPipe(offered.descriptionOf("ft_pipe"));
		for(const std::string& tool : toolGroups::toolNames()) {
			test.check("ft_pipe lists " + tool, text::isOneOf(tool, inPipe), text::join(", ", inPipe));
		}
		for(const std::string tool : {"show", "write", "batch", "grep", "find", "pipe", "tally", "stats", "hash", "time",
			"reach", "port", "http", "ps"}) {
			test.check("the server names ft_" + tool + " to its client", !offered.placesNaming(tool).empty());
		}
		for(const auto& [runner, arguments] : callsWithStep("whoami")) {
			const mcpClient::reply run = server.call("ft_" + runner, arguments);
			test.check("ft_" + runner + " runs a step whose tool is on", !run.isError, run.text);
		}
	}

	const testGroup ONE_BY_ONE("settings", testPerTool());
	const testGroup ALL("settings", {{"with every tool", withEveryTool}});
}
