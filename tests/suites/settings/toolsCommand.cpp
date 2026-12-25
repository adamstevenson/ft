// ft tools: what it lists, and how it changes the settings file.
#include "files.h"
#include "settingsSuite.h"
#include "toolGroups.h"

#include <sys/stat.h>

namespace {
	const std::string RECONNECT = "in Claude Code, /mcp reconnects it";

	Json saved(const testCase& test) {
		return Json::parse(test.read(settingsSuite::file())).value;
	}

	void changes(testCase& test, const std::string& label, const Strings& arguments, const Json& expected) {
		Strings line = {"tools"};
		line.insert(line.end(), arguments.begin(), arguments.end());
		const programAnswer run = test.ft(line);
		test.same(label, saved(test), expected);
		test.check(label + ": it names the file and says that open sessions have to reconnect", run.exit == 0
			&& run.says(settingsSuite::file() + " is written") && run.says(RECONNECT), run.all());
	}

	Json offOnly(const Json& names) {
		return Json::object({{"tools", Json::object({{"off", names}})}});
	}

	void listing(testCase& test) {
		const programAnswer fresh = test.ft({"tools"});
		test.check("without a file all are on but ft_rs, and the place of the file is named", fresh.exit == 0
			&& fresh.verdict() == "57 of the 58 tools are on; there is no settings file at " + settingsSuite::file() + "."
			&& fresh.says("ft_rs is off because the settings name no \"relay\" program."), fresh.all());
		for(const auto& [group, tools] : toolGroups::all()) {
			test.check("the listing has the group " + group, fresh.says("\n" + group + "\n  on   ft_" + tools[0]), fresh.output);
			for(const std::string& tool : tools) test.check("and ft_" + tool, fresh.says("ft_" + tool), fresh.output);
		}

		settingsSuite::use(test, settingsSuite::off({"network", "ft_kill"}));
		const programAnswer some = test.ft({"tools"});
		test.check("with a file the first line names it as what says so", some.exit == 0
			&& some.verdict() == "53 of the 58 tools are on, as " + settingsSuite::file() + " says.", some.all());
		test.check("a group that is off, and one that is partly",
			some.says("\nnetwork\n  off  ft_http ft_dns ft_tls ft_reach\n")
			&& some.says("\n  off  ft_kill\n"), some.output);
	}

	void turningOff(testCase& test) {
		changes(test, "off makes the file and its folder", {"off", "kill"}, offOnly(Json::list({"ft_kill"})));
		changes(test, "a group joins it", {"off", "network"}, offOnly(Json::list({"ft_kill", "network"})));
		changes(test, "a group takes the place of its tools", {"off", "system"}, offOnly(Json::list({"network", "system"})));
		const std::string before = test.read(settingsSuite::file());
		const programAnswer again = test.ft({"tools", "off", "ft_kill", "http"});
		test.check("what is off already changes nothing", again.exit == 0 && again.says("Nothing to change: ")
			&& !again.says(RECONNECT) && test.read(settingsSuite::file()) == before, again.all());
	}

	void turningOn(testCase& test) {
		settingsSuite::use(test, offOnly(Json::list({"network", "ft_kill"})));
		changes(test, "on takes a tool out", {"on", "kill"}, offOnly(Json::list({"network"})));
		changes(test, "on splits a group for one of its tools", {"on", "ft_http"},
			offOnly(Json::list({"ft_dns", "ft_tls", "ft_reach"})));
		changes(test, "on takes a group out by its tools", {"on", "network"}, Json::object());

		settingsSuite::use(test, Json::object({{"tools", Json::object({{"only", Json::list({"read"})},
			{"off", Json::list({"ft_grep"})}})}}));
		changes(test, "on adds to only, and takes out of off", {"on", "grep", "edit"},
			Json::object({{"tools", Json::object({{"only", Json::list({"read", "edit"})}})}}));
	}

	// The names that ft tools writes give the server the tools that ft tools says are on.
	void asServed(testCase& test) {
		for(const Strings& arguments : {Strings{"tools", "off", "network", "ft_run", "pipe"},
			Strings{"tools", "on", "ft_dns"}, Strings{"tools", "off", "edit", "files"}, Strings{"tools", "on", "run"}}) {
			test.ft(arguments);
			const std::string said = test.ft({"tools"}).verdict();
			mcpClient server;
			const std::size_t served = settingsSuite::offer::of(server).tools.size();
			test.check("after ft " + text::join(" ", arguments) + " the server has as many tools as ft tools says",
				text::startsWith(said, std::to_string(served) + " of the 58 tools are on"), said);
		}
	}

	void reset(testCase& test) {
		const Json others = Json::object({{"zone", "Europe/London"},
			{"exec", Json::object({{"programs", Json::list({"x"})}})}});
		Json all = others;
		all["tools"] = Json::object({{"only", Json::list({"read"})}});
		settingsSuite::use(test, all);
		changes(test, "reset takes the tools out and keeps every other key", {"reset"}, others);
		const programAnswer again = test.ft({"tools", "reset"});
		test.check("a second reset has nothing to change", again.exit == 0 && again.says("Nothing to change: "), again.all());
	}

	void keptFile(testCase& test) {
		const std::string kept = test.newFolder() + "/kept.json";
		test.write(kept, R"({"zone":"Europe/London","tools":{"off":["ft_ls"]},"relay":"/bin/echo"})", 0600);
		test.write(settingsSuite::file() + ".sample", "{}");
		test.makeLink(kept, settingsSuite::file());
		const programAnswer run = test.ft({"tools", "off", "ft_kill"});
		test.check("the other keys stay, in their order", run.exit == 0 && Json::parse(test.read(kept)).value.plain()
			== R"({"zone":"Europe/London","tools":{"off":["ft_ls","ft_kill"]},"relay":"/bin/echo"})", test.read(kept));
		test.check("a link to the file stays a link", files::isLink(settingsSuite::file()));
		const std::optional<struct stat> status = files::status(kept);
		test.check("and the file keeps its mode", status && (status->st_mode & 07777) == 0600);
	}

	void refusals(testCase& test) {
		settingsSuite::use(test, offOnly(Json::list({"ft_ls"})));
		const std::string before = test.read(settingsSuite::file());
		const programAnswer unknown = test.ft({"tools", "off", "ft_kill", "ntwork"});
		test.check("a name that is none is refused with the one it is like", unknown.exit == 1 && unknown.output.empty()
			&& unknown.complains(R"("ntwork" is neither a tool nor a group (did you mean "network"?))"), unknown.all());
		for(const Strings& arguments : {Strings{"tools", "off"}, Strings{"tools", "on"}, Strings{"tools", "reset", "ft_ls"},
			Strings{"tools", "ft_ls"}}) {
			const programAnswer run = test.ft(arguments);
			test.check("ft " + text::join(" ", arguments) + " gets the usage", run.exit == 1
				&& run.complains("usage: ft tools"), run.all());
		}
		test.same("and none of them changes the file", test.read(settingsSuite::file()), before);
	}

	void relayTurnedOn(testCase& test) {
		settingsSuite::use(test, offOnly(Json::list({"ft_rs"})));
		const programAnswer run = test.ft({"tools", "on", "ft_rs"});
		test.check("turning ft_rs on without a relay says that it stays off", run.exit == 0
			&& run.says("ft_rs is off because the settings name no \"relay\" program."), run.all());
		const programAnswer again = test.ft({"tools", "on", "ft_rs"});
		test.check("and says so again when there is nothing to change", again.says("Nothing to change: ")
			&& again.says("ft_rs is off because the settings name no \"relay\" program."), again.all());
	}

	void helpAndSchema(testCase& test) {
		const programAnswer help = test.ft({"help", "tools"});
		test.check("ft help tools explains the names", help.exit == 0 && help.says("usage: ft tools")
			&& help.says("run is the group; the tool is ft_run"), help.all());
		for(const auto& [group, tools] : toolGroups::all()) test.check("and lists " + group, help.says("\n  " + group + " "));
		for(const std::string key : {"\"only\"", "\"exec\"", "\"relay\"", "\"zone\""}) {
			test.check("and explains the key " + key, help.says(key), help.output);
		}
		test.check("ft help lists it", test.ft({"help"}).says("tools"));
		test.check("ft schema does not, as it is no tool of the server", !test.ft({"schema"}).says("\"ft_tools\""));
	}

	const testGroup GROUP("settings", {{"ft tools", listing}, {"ft tools off", turningOff}, {"ft tools on", turningOn},
		{"ft tools against the server", asServed}, {"ft tools reset", reset}, {"what ft tools keeps", keptFile},
		{"what ft tools refuses", refusals}, {"ft tools on ft_rs", relayTurnedOn}, {"help of ft tools", helpAndSchema}});
}
