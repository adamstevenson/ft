// Which tools "only" and "off" leave, by group and by name, and what the instructions say then.
#include "encoding.h"
#include "servedInstructions.h"
#include "settingsSuite.h"
#include "testEnvironment.h"
#include "toolGroups.h"

#include <algorithm>

namespace {
	using settingsSuite::offer;

	// What the server tells a client when every tool is on.
	const std::string WHOLE_INSTRUCTIONS = "The ft tools replace the shell. Always loaded: ft_show, ft_write, ft_ls, "
		"ft_find, ft_grep, ft_batch, ft_pipe. Read the task, then ask independent questions in ONE ft_pipe call, a step "
		"each: a step names any ft tool but the editors, rm and rs, loaded or not, with no ToolSearch, and ft_pipe's "
		"description lists every tool's parameters. Dependent steps go in the same call: piped lines fill the next "
		"tool's list (urls, targets, paths), and as/from names an output for a later step. Load a tool only to call it "
		"directly, all in ONE ToolSearch call (select:ft_http,ft_tally,...); a tool called unloaded is refused. Shared "
		"parameters mean the same in every tool: base is the absolute folder relative paths resolve against; paths and "
		"files are interchangeable and take files, folders or globs (ft_replace, ft_rm, ft_archive, ft_df, ft_mkdir: no "
		"globs; ft_show: no folders); name, iname, size, type and exclude pick files as in ft_find; filter is a PCRE "
		"that keeps only the matching result lines (the "
		"first, summary line stays). Every result you take in is paid for on every later "
		"turn: ask for the answer, not the raw data. Counting or totals: ft_tally counts values, ft_stats sums and averages; "
		"access logs by field, not regex: field=ip where=status>=500; do not read the lines and count them yourself. "
		"Duplicate files: ft_hash compare=true. Epoch dates and spans: ft_time. Does a port accept connections: ft_reach "
		"(ft_port shows what listens here). Give a tool every target at once (ft_http urls, ft_reach targets, ft_show files "
		"or reads); other calls go in the same turn. A write, move, copy, delete, kill or stop that says it succeeded is "
		"final: do not check it. Prefer the purpose-built tool to a script. Who holds a file open, deleted files still "
		"taking space: ft_ps holding=[...], deleted=true.";

	offer offeredWith(testCase& test, const Json& settings) {
		settingsSuite::use(test, settings);
		mcpClient server;
		return offer::of(server);
	}

	Strings fullNames(Strings tools) {
		for(std::string& tool : tools) tool = "ft_" + tool;
		std::sort(tools.begin(), tools.end());
		return tools;
	}

	// Of the tools given, those the server speaks of all the same.
	Strings stillNamed(const offer& offered, const Strings& tools) {
		Strings named;
		std::copy_if(tools.begin(), tools.end(), std::back_inserter(named),
			[&](const std::string& tool) { return !offered.placesNaming(tool).empty(); });
		return named;
	}

	void checkInstructions(testCase& test, const std::string& label, const offer& offered) {
		const std::size_t length = encoding::length(offered.instructions);
		test.check("the instructions " + label + " are whole sentences within the limit", length > 0
			&& length < servedInstructions::MOST_CHARACTERS && !text::contains(offered.instructions, "  ")
			&& text::endsWith(offered.instructions, "."), offered.instructions);
	}

	void wholeInstructions(testCase& test) {
		test.same("with every tool on the instructions are these words",
			offeredWith(test, settingsSuite::off({})).instructions, WHOLE_INSTRUCTIONS);
	}

	void eachGroup(testCase& test) {
		for(const auto& [group, tools] : toolGroups::all()) {
			const offer without = offeredWith(test, settingsSuite::off({group}));
			test.same("off " + group + " leaves the tools of the other groups", without.names(), settingsSuite::allBut(tools));
			test.same("and nothing names one of " + group, stillNamed(without, tools), Json::list());
			checkInstructions(test, "without " + group, without);

			const offer alone = offeredWith(test, settingsSuite::only({group}));
			test.same("only " + group + " serves its tools", alone.names(), fullNames(tools));
			Strings others = toolGroups::toolNames();
			std::erase_if(others, [&tools](const std::string& tool) { return text::isOneOf(tool, tools); });
			test.same("and nothing names one of another group", stillNamed(alone, others), Json::list());
			checkInstructions(test, "with only " + group, alone);
		}
	}

	// With few tools on, a text must not speak of parameters and ways that only the others have.
	void smallSets(testCase& test) {
		const offer time = offeredWith(test, settingsSuite::only({"time"}));
		checkInstructions(test, "with ft_time alone", time);
		for(const std::string word : {"globs", "base is", "pick files", "urls"}) {
			test.check("ft_time alone brings no word of: " + word, !text::contains(time.instructions, word), time.instructions);
		}
		const offer stats = offeredWith(test, settingsSuite::only({"stats", "grep"}));
		const std::string ofStats = stats.descriptionOf("ft_stats");
		test.check("ft_stats without ft_pipe names two sources", text::contains(ofStats, "first group) or from numbers"),
			ofStats);
		const std::string ofGrep = stats.descriptionOf("ft_grep");
		test.check("ft_grep without ft_batch says nothing of pins", !ofGrep.empty() && !text::contains(ofGrep, "pin"), ofGrep);
		const offer exec = offeredWith(test, settingsSuite::only({"exec"}));
		const std::string ofExec = exec.descriptionOf("ft_exec");
		test.check("ft_exec alone promises no other tool", !ofExec.empty() && !text::contains(ofExec, "its own ft tool"),
			ofExec);
	}

	// A tool is in one group, and the groups hold what the server has.
	void groupsAgainstServer(testCase& test) {
		Strings grouped = fullNames(toolGroups::toolNames());
		test.check("no tool is in two groups", std::adjacent_find(grouped.begin(), grouped.end()) == grouped.end(),
			text::join(", ", grouped));
		test.same("the groups hold every tool the server has", offeredWith(test, settingsSuite::off({})).names(), grouped);
	}

	void precedence(testCase& test) {
		Json both = settingsSuite::only({"read", "kill"});
		both["tools"]["off"] = Strings{"ft_grep", "tally"};
		Strings expected = toolGroups::toolsOf("read");
		std::erase_if(expected, [](const std::string& tool) { return tool == "grep" || tool == "tally"; });
		expected.push_back("kill");
		test.same("only and off together: off wins", offeredWith(test, both).names(), fullNames(expected));

		test.same("ft_run is the one tool", offeredWith(test, settingsSuite::off({"ft_run"})).names(),
			settingsSuite::allBut({"run"}));
		test.same("run is the group", offeredWith(test, settingsSuite::off({"run"})).names(),
			settingsSuite::allBut(toolGroups::toolsOf("run")));
		test.same("a tool is named with ft_ or without", offeredWith(test, settingsSuite::only({"show", "ft_ls"})).names(),
			Json::list({"ft_ls", "ft_show"}));
		test.same("an empty only leaves no tool", offeredWith(test, settingsSuite::only({})).names(), Json::list());
	}

	// The file is read when the server starts: what changes after that is for the next one.
	void readAtTheStart(testCase& test) {
		settingsSuite::use(test, settingsSuite::off({"network"}));
		mcpClient server;
		const Strings before = offer::of(server).names();
		settingsSuite::use(test, settingsSuite::off({"read"}));
		test.same("a server keeps the tools it started with", offer::of(server).names(), before);
		test.write("a.txt", "one\n");
		const mcpClient::reply shown = server.call("ft_show", Json::object({{"file", test.pathOf("a.txt")}}));
		test.check("and runs them", !shown.isError && shown.says("1:one"), shown.text);
		mcpClient next;
		test.same("the next server has the new ones", offer::of(next).names(),
			settingsSuite::allBut(toolGroups::toolsOf("read")));
	}

	void placesOfTheFile(testCase& test) {
		const std::string home = test.newFolder();
		const std::string configHome = test.newFolder();
		test.write(home + "/.config/ft/config.json", R"({"tools":{"only":["ft_ls"]}})");
		test.write(configHome + "/ft/config.json", R"({"tools":{"only":["ft_show"]}})");
		test.write("own.json", R"({"tools":{"only":["ft_grep"]}})");
		const auto servedWith = [](const std::optional<std::string>& home, const std::optional<std::string>& configHome,
			const std::optional<std::string>& named) {
			mcpClient server({.environment = testEnvironment::with({{"HOME", home}, {"XDG_CONFIG_HOME", configHome},
				{"FT_CONFIG", named}})});
			return offer::of(server).names();
		};
		test.same("FT_CONFIG names the file", servedWith(home, configHome, test.pathOf("own.json")), Json::list({"ft_grep"}));
		test.same("else it is in XDG_CONFIG_HOME", servedWith(home, configHome, std::nullopt), Json::list({"ft_show"}));
		test.same("else in ~/.config", servedWith(home, std::nullopt, std::nullopt), Json::list({"ft_ls"}));
		test.same("no file leaves every tool on but the relay, which nothing names",
			servedWith(test.newFolder(), std::nullopt, std::nullopt), settingsSuite::allBut({"rs"}));
	}

	const testGroup GROUP("settings", {{"the whole instructions", wholeInstructions}, {"each group", eachGroup},
		{"small sets", smallSets},
		{"the groups against the server", groupsAgainstServer}, {"only and off", precedence},
		{"the file is read at the start", readAtTheStart}, {"places of the file", placesOfTheFile}});
}
