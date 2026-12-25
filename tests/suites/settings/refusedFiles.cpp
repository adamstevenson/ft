// A settings file that cannot be used: the server says why and does not start, and ft tools leaves the file as it is.
#include "settingsSuite.h"

#include <unistd.h>

namespace {
	// The server's answer to initialize, and all else it says, for the file as it is now.
	void refusesToStart(testCase& test, const std::string& label, const std::string& reason) {
		const programAnswer answer = programAnswer::of({builtPrograms::path("ft-mcp")},
			{.input = mcpClient::line("first", "initialize") + "\n" + mcpClient::line(2, "tools/list") + "\n"});
		const std::string words = "the settings file " + settingsSuite::file() + " cannot be used: ";
		test.check(label + ": the server ends with exit 1", answer.exit == 1, answer.all());
		test.check(label + ": its stderr names the file and the reason", answer.complains("ft-mcp: " + words)
			&& answer.complains(reason), answer.errors);
		const Json reply = answer.json();
		test.same(label + ": the answer to initialize is an error", reply["id"], "first");
		const std::string message = reply["error"]["message"].text();
		test.check(label + ": with the same reason", text::contains(message, words) && text::contains(message, reason),
			answer.output);
	}

	void refusesContent(testCase& test, const std::string& label, const std::string& content, const std::string& reason) {
		test.write(settingsSuite::file(), content);
		refusesToStart(test, label, reason);
		for(const Strings& arguments : {Strings{"tools"}, Strings{"tools", "off", "ft_ls"}, Strings{"tools", "reset"}}) {
			const programAnswer run = test.ft(arguments);
			test.check(label + ": ft " + text::join(" ", arguments) + " says so too",
				run.exit == 1 && run.output.empty() && run.complains(reason), run.all());
		}
		test.same(label + ": and the file is left as it was", test.read(settingsSuite::file()), content);
	}

	void unknownNames(testCase& test) {
		refusesContent(test, "a tool mistyped in off", R"({"tools":{"off":["ft_kil"]}})",
			R"(in tools.off, "ft_kil" is neither a tool nor a group (did you mean "ft_kill"?))");
		refusesContent(test, "a group mistyped in only", R"({"tools":{"only":["read","netwrok"]}})",
			R"(in tools.only, "netwrok" is neither a tool nor a group (did you mean "network"?))");
		refusesContent(test, "a name in capitals", R"({"tools":{"off":["FT_KILL"]}})", R"("FT_KILL" is neither)");
		refusesContent(test, "an empty name", R"({"tools":{"off":[""]}})", R"("" is neither a tool nor a group)");
	}

	void unknownKeys(testCase& test) {
		refusesContent(test, "a key beside the known ones", R"({"tool":{"off":["ft_kill"]}})",
			R"(it has the key "tool", which means nothing there; the keys are tools, exec, relay, zone)");
		refusesContent(test, "a key mistyped in tools", R"({"tools":{"of":["ft_kill"]}})",
			R"(it has the key "of" in "tools")");
		refusesContent(test, "a key twice", R"({"tools":{"off":["ft_kill"],"off":["ft_ls"]}})", "it gives a key twice");
	}

	void wrongValues(testCase& test) {
		refusesContent(test, "no JSON", "{\"tools\":", "it is not valid JSON");
		refusesContent(test, "a comma missing on the third line", "{\n\t\"zone\": \"UTC\"\n\t\"relay\": \"x\"\n}",
			"it is not valid JSON: line 3, column 2: expected , or } after a member");
		refusesContent(test, "an empty file", "", "it is not valid JSON");
		refusesContent(test, "a list", "[]", "it has to be one JSON object");
		refusesContent(test, "tools as a list", R"({"tools":["ft_kill"]})", R"("tools" has to be an object)");
		refusesContent(test, "off as a text", R"({"tools":{"off":"ft_kill"}})", "tools.off has to be a list of names");
		refusesContent(test, "off holding a number", R"({"tools":{"off":[1]}})", "tools.off has to be a list of names");
		refusesContent(test, "off as null", R"({"tools":{"off":null}})", "tools.off has to be a list of names");
		refusesContent(test, "a program with a folder", R"({"exec":{"programs":["/usr/bin/id"]}})",
			R"(exec.programs names "/usr/bin/id")");
		refusesContent(test, "a program with arguments", R"({"exec":{"programs":["ls -l"]}})",
			R"(exec.programs names "ls -l")");
		refusesContent(test, "an empty relay", R"({"relay":""})", R"("relay" has to be a text that is not empty)");
		refusesContent(test, "a zone nobody knows", R"({"zone":"Europe/Londn"})", R"("zone" is "Europe/Londn")");
	}

	void unreadable(testCase& test) {
		test.makeFolder(settingsSuite::file());
		refusesToStart(test, "a folder in its place", "it is not a regular file");
		if(::getuid() == 0) return;
		const std::string closed = test.pathOf("closed.json");
		test.write(closed, "{}", 0200);
		const programAnswer answer = programAnswer::ofShell("FT_CONFIG=" + closed + " " + builtPrograms::path("ft-mcp"),
			{.input = mcpClient::line(1, "initialize") + "\n"});
		test.check("a file this user may not read stops the server", answer.exit == 1
			&& answer.complains("it cannot be read: Permission denied") && answer.says("Permission denied"), answer.all());
	}

	void brokenLink(testCase& test) {
		test.write(settingsSuite::file() + ".sample", "{}");
		test.makeLink("nowhere.json", settingsSuite::file());
		refusesToStart(test, "a link that leads nowhere", "it cannot be read: No such file or directory");
	}

	void silentClient(testCase& test) {
		test.write(settingsSuite::file(), "no JSON");
		const programAnswer answer = programAnswer::of({builtPrograms::path("ft-mcp")});
		test.check("a client that asks nothing gets the reason on stderr alone",
			answer.exit == 1 && answer.output.empty() && answer.complains("it is not valid JSON"), answer.all());
	}

	void otherCommands(testCase& test) {
		test.write(settingsSuite::file(), "no JSON");
		test.write("a.txt", "one\n");
		const programAnswer shown = test.ft({"show", "a.txt"});
		test.check("a command that takes nothing from the file runs all the same", shown.exit == 0 && shown.says("1:one"),
			shown.all());
	}

	const testGroup GROUP("settings", {{"names that are none", unknownNames}, {"keys that are none", unknownKeys},
		{"values that are none", wrongValues}, {"a file that cannot be read", unreadable},
		{"a broken link", brokenLink}, {"a client that asks nothing", silentClient}, {"other commands", otherCommands}});
}
