// The settings file that FT_CONFIG names: one that is not there stops the server, and a relative path is taken from the
// folder the server is started in.
#include "sandbox.h"
#include "settingsSuite.h"
#include "testEnvironment.h"

namespace {
	using settingsSuite::offer;

	const std::string NAMED = "FT_CONFIG";
	const std::string ONLY_GREP = R"({"tools":{"only":["ft_grep"]}})";
	const std::string NOT_THERE = " cannot be used: FT_CONFIG names it, and there is no such file";

	void refusesToStart(testCase& test, const std::string& label, const programAnswer& answer, const std::string& reason) {
		test.check(label + ": the server ends with exit 1", answer.exit == 1, answer.all());
		test.check(label + ": its stderr says why", answer.complains("ft-mcp: " + reason), answer.errors);
		const Json reply = answer.json();
		test.same(label + ": the answer to initialize is an error", reply["id"], "first");
		test.check(label + ": with the same reason", text::contains(reply["error"]["message"].text(), reason),
			answer.output);
	}

	programOptions initializing() {
		return {.input = mcpClient::line("first", "initialize") + "\n"};
	}

	void missingFile(testCase& test) {
		testEnvironment::set("HOME", test.pathOf("home"));
		// The usual file does not take the place of the one that is named.
		settingsSuite::use(test, settingsSuite::off({"run"}));
		const std::vector<std::pair<std::string, std::string>> names = {{test.pathOf("ft.jsn"), test.pathOf("ft.jsn")},
			{test.pathOf("moved/ft.json"), test.pathOf("moved/ft.json")}, {"ft.jsn", test.pathOf("ft.jsn")},
			{"~/ft.jsn", test.pathOf("home/ft.jsn")}};
		for(const auto& [name, path] : names) {
			testEnvironment::set(NAMED, name);
			refusesToStart(test, name, programAnswer::of({builtPrograms::path("ft-mcp")}, initializing()),
				"the settings file " + path + NOT_THERE);
		}
	}

	void emptyName(testCase& test) {
		settingsSuite::use(test, settingsSuite::only({"ft_grep"}));
		testEnvironment::set(NAMED, "");
		mcpClient server;
		test.same("an empty FT_CONFIG names nothing, and the usual file holds", offer::of(server).names(),
			Json::list({"ft_grep"}));
	}

	void fileMadeByTools(testCase& test) {
		testEnvironment::set(NAMED, "new.json");
		const programAnswer made = test.ft({"tools", "off", "ft_kill", "ft_rs"});
		test.check("ft tools makes the file that is named", made.exit == 0 && made.says("new.json is written"), made.all());
		mcpClient server;
		test.same("and the server starts with it", offer::of(server).names(), settingsSuite::allBut({"kill", "rs"}));
	}

	void folderThatIsGone(testCase& test) {
		testEnvironment::set(NAMED, "ft.json");
		const programAnswer answer = programAnswer::ofShell("mkdir gone && cd gone && rmdir ../gone && exec "
			+ builtPrograms::path("ft-mcp"), initializing());
		refusesToStart(test, "a relative path in a folder that is gone", answer,
			"FT_CONFIG names ft.json, a relative path, and the current folder is gone");
	}

	void otherSandboxFolder(testCase& test) {
		if(!sandbox::missing().empty()) return;
		test.makeFolder("home");
		testEnvironment::set("HOME", test.pathOf("home"));
		testEnvironment::set(NAMED, "ft.json");
		test.write("ft.json", ONLY_GREP);
		// What can write in the sandbox could have made this one.
		test.write("project/ft.json", R"({"tools":{"only":["ft_ls"]}})");
		mcpClient server({builtPrograms::path("ft-mcp"), "--sandbox", test.pathOf("project")}, {});
		test.same("the file is the one in the folder the server is started in", offer::of(server).names(),
			Json::list({"ft_grep"}));
	}

	const testGroup GROUP("settings", {{"a named file that is not there", missingFile}, {"an empty name", emptyName},
		{"a named file made by ft tools", fileMadeByTools}, {"a relative name in no folder", folderThatIsGone},
		{"a relative name and another sandbox folder", otherSandboxFolder}});
}
