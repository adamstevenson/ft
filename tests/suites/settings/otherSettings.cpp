// The settings beside the tools: programs added to ft_exec, the relay of ft_rs, and the zone of ft time and ft cron.
#include "settingsFile.h"
#include "settingsSuite.h"
#include "stateFolder.h"
#include "testEnvironment.h"

namespace {
	using settingsSuite::offer;

	// A program on PATH that no list of ft_exec holds.
	Strings withOwnProgram(testCase& test, const std::string& name) {
		test.write("bin/" + name, "#!/bin/sh\necho \"own $*\"\n", 0755);
		return testEnvironment::with({{"PATH", test.pathOf("bin") + ":" + process::environmentValue("PATH")}});
	}

	Json execOf(const testCase& test, const std::string& command) {
		return Json::object({{"command", command}, {"base", test.folder()}});
	}

	void addedProgram(testCase& test) {
		const startOptions options = {.environment = withOwnProgram(test, "mytool")};
		const mcpClient::reply before = mcpClient::callAlone("ft_exec", execOf(test, "mytool a"), options);
		test.check("a program on no list is refused", before.isError && before.says("mytool is not on its list"),
			before.text);

		settingsSuite::use(test, Json::object({{"exec", Json::object({{"programs", Json::list({"mytool"})}})}}));
		mcpClient server(options);
		const mcpClient::reply run = server.call("ft_exec", execOf(test, "mytool a b"));
		test.check("exec.programs adds it", !run.isError && run.says("own a b"), run.text);
		const std::string description = offer::of(server).descriptionOf("ft_exec");
		test.check("the description lists it after the others", text::contains(description, "sha256sum, mytool."),
			description);
		const mcpClient::reply listed = server.call("ft_exec", execOf(test, "node --version"));
		test.check("the list is added to, not replaced", !listed.says("is not on its list"), listed.text);
		const mcpClient::reply job = server.call("ft_job", Json::object({{"action", "start"}, {"command", "mytool"},
			{"base", test.folder()}}));
		test.check("ft_job starts it too", !job.isError, job.text);
	}

	// What the user names is run, though ft_exec would name another tool or refuse it.
	void namedOverOtherLists(testCase& test) {
		settingsSuite::use(test, Json::object({{"exec", Json::object({{"programs", Json::list({"wc", "ln", "curl"})}})}}));
		test.write("a.txt", "one\ntwo\n");
		const mcpClient::reply counted = mcpClient::callAlone("ft_exec", execOf(test, "wc -l a.txt"));
		test.check("a program with an ft tool of its own", !counted.isError && counted.says("2 a.txt"), counted.text);
		const mcpClient::reply linked = mcpClient::callAlone("ft_exec", execOf(test, "ln a.txt b.txt"));
		test.check("a program held to be unsafe", !linked.isError && test.read("b.txt") == "one\ntwo\n", linked.text);
		const mcpClient::reply sent = mcpClient::callAlone("ft_exec", execOf(test, "curl -d x http://127.0.0.1:1/"));
		test.check("curl still only reads", sent.isError && sent.says("curl -d is not among the options"), sent.text);
	}

	void relay(testCase& test) {
		settingsSuite::use(test, Json::object());
		mcpClient without;
		test.same("without a relay there is no ft_rs", offer::of(without).names(), settingsSuite::allBut({"rs"}));

		test.write("relay", "#!/bin/sh\necho \"over there: $1\"\nexit 3\n", 0755);
		settingsSuite::use(test, Json::object({{"relay", test.pathOf("relay")}}));
		mcpClient server;
		test.same("the relay named brings it", offer::of(server).names(), settingsSuite::allBut({}));
		const mcpClient::reply run = server.call("ft_rs", Json::object({{"command", "uptime -p"}, {"dir", test.folder()}}));
		test.check("it gets the command as one argument, and its exit code is told", run.says("exit 3")
			&& run.says("over there: uptime -p"), run.text);
	}

	void relayInHome(testCase& test) {
		const std::string home = test.newFolder();
		test.write(home + "/bin/relay", "#!/bin/sh\necho \"home $1\"\n", 0755);
		settingsSuite::use(test, Json::object({{"relay", "~/bin/relay"}}));
		const mcpClient::reply run = mcpClient::callAlone("ft_rs", Json::object({{"command", "ls"}}),
			{.environment = testEnvironment::with({{"HOME", home}})});
		test.check("~/ is the user's home, where it runs without dir", !run.isError && run.says("home ls"), run.text);
	}

	void relayWithoutHome(testCase& test) {
		test.write("relay", "#!/bin/sh\npwd\n", 0755);
		settingsSuite::use(test, Json::object({{"relay", test.pathOf("relay")}}));
		const mcpClient::reply run = mcpClient::callAlone("ft_rs", Json::object({{"command", "ls"}}),
			{.environment = testEnvironment::with({{"HOME", std::nullopt}})});
		test.check("without HOME it runs in the home folder of the account", !run.isError, run.text);
	}

	void relayNotThere(testCase& test) {
		settingsSuite::use(test, Json::object({{"relay", "/nowhere/relay"}}));
		const programAnswer answer = programAnswer::of({builtPrograms::path("ft-mcp")},
			{.input = mcpClient::line(1, "tools/list") + "\n"});
		test.check("a relay that is not there leaves the server without ft_rs, and stderr says why", answer.exit == 0
			&& answer.says("ft_show") && !answer.says("ft_rs")
			&& answer.complains("ft_rs is not served, as its relay, /nowhere/relay, is not there or cannot be run"),
			answer.errors);
		const programAnswer tools = test.ft({"tools"});
		test.check("and so does ft tools", tools.exit == 0
			&& tools.says("ft_rs is off because its relay, /nowhere/relay, is not there or cannot be run."), tools.all());
	}

	// stderr of a server whose settings name a relay that is not there.
	std::string warningWith(const std::string& ownRelay) {
		return programAnswer::of({builtPrograms::path("ft-mcp")}, {.input = mcpClient::line(1, "ping") + "\n",
			.environment = testEnvironment::with({{"FTMCP_RS_BINARY", ownRelay}})}).errors;
	}

	void relayNotMissed(testCase& test) {
		settingsSuite::use(test, Json::object({{"relay", "/nowhere/relay"}}));
		test.write("relay", "#!/bin/sh\n", 0755);
		test.same("nothing is said of it when ft_rs is served with another", warningWith(test.pathOf("relay")), "");
		settingsSuite::use(test, Json::object({{"relay", "/nowhere/relay"},
			{"tools", Json::object({{"off", Json::list({"ft_rs"})}})}}));
		test.same("or is turned off", warningWith(""), "");
	}

	programAnswer timeWith(const testCase& test, const std::optional<std::string>& zone, const std::string& machine) {
		return test.ft({"time", "--at", "1796787000"},
			{.environment = testEnvironment::with({{"FT_ZONE", zone}, {"TZ", machine}})});
	}

	void zone(testCase& test) {
		const programAnswer own = timeWith(test, std::nullopt, "Asia/Tokyo");
		test.check("without a zone in the settings ft time shows UTC and the machine's", own.lines().size() == 4
			&& own.says("Asia/Tokyo (local)  2026-12-09 12:30:00 JST"), own.all());
		const programAnswer utc = timeWith(test, std::nullopt, "UTC");
		test.check("a machine in UTC gets the one line", utc.exit == 0 && utc.lines().size() == 3, utc.all());

		settingsSuite::use(test, Json::object({{"zone", "Europe/London"}}));
		const programAnswer settled = timeWith(test, std::nullopt, "Asia/Tokyo");
		test.check("the zone of the settings is shown beside them", settled.says("Asia/Tokyo (local)")
			&& settled.says("Europe/London       2026-12-09 03:30:00 GMT"), settled.all());
		const programAnswer chosen = timeWith(test, "America/Chicago", "UTC");
		test.check("FT_ZONE wins over it", chosen.says("America/Chicago") && !chosen.says("Europe/London"), chosen.all());

		settingsSuite::use(test, Json::object({{"zone", "+05:30"}}));
		const programAnswer offset = timeWith(test, std::nullopt, "UTC");
		test.check("a zone may be an offset", offset.exit == 0 && offset.says("2026-12-09 09:00:00 (UTC+5:30)"),
			offset.all());
	}

	void zoneOfCron(testCase& test) {
		test.write("own.cron", "0 9 * * * /bin/report\n");
		const auto nextRun = [&test](const std::optional<std::string>& zone) {
			return test.ft({"cron", "--from", "2026-07-01T00:00Z", "own.cron"},
				{.environment = testEnvironment::with({{"FT_ZONE", zone}, {"TZ", "UTC"}})});
		};
		const programAnswer utc = nextRun(std::nullopt);
		test.check("ft cron on a machine in UTC gives the next run once", utc.says("next 2026-07-01 09:00 UTC (in "),
			utc.all());
		settingsSuite::use(test, Json::object({{"zone", "Europe/London"}}));
		const programAnswer settled = nextRun(std::nullopt);
		test.check("and in the zone of the settings", settled.says("next 2026-07-01 09:00 UTC = 2026-07-01 10:00 BST (in "),
			settled.all());
		const programAnswer chosen = nextRun("Asia/Tokyo");
		test.check("FT_ZONE wins there too", chosen.says("UTC = 2026-07-01 18:00 JST (in "), chosen.all());
		test.answers("an FT_ZONE that is no zone is an error", nextRun("Asia/Tokio"), 1,
			"FT_ZONE names no time zone: 'Asia/Tokio'");
	}

	// As some services start their programs. Without the account's home folder these would lie in the root folder.
	void foldersWithoutHome(testCase& test) {
		for(const char* name : {"HOME", "XDG_STATE_HOME", "CLAUDE_CONFIG_DIR"}) testEnvironment::unset(name);
		test.same("without HOME what outlasts a call is in the home folder of the account", stateFolder::of("jobs"),
			settingsFile::expanded("~/.local/state/ft/jobs"));
		const programAnswer status = programAnswer::of({builtPrograms::path("ft-hook"), "status"});
		test.check("and so are Claude Code's settings",
			status.says(" " + settingsFile::expanded("~/.claude/settings.json")), status.all());
	}

	const testGroup GROUP("settings", {{"a program added to ft_exec", addedProgram},
		{"an added program over the other lists", namedOverOtherLists}, {"the relay", relay},
		{"the relay in the home folder", relayInHome}, {"the relay without HOME", relayWithoutHome},
		{"a relay that is not there", relayNotThere},
		{"a relay that is not missed", relayNotMissed}, {"the zone", zone},
		{"the zone of ft cron", zoneOfCron}, {"folders without HOME", foldersWithoutHome}});
}
