// ft_run: a hardened run in a folder whose name means something to php's settings, which scripts start programs, and
// code that is a command line or takes php long to check.
#include "files.h"
#include "mcpSuite.h"
#include "phpSandbox.h"
#include "process.h"
#include "testEnvironment.h"

#include <csignal>

namespace {
	using reply = mcpClient::reply;

	const std::string PROBE = "<?php\necho function_exists('exec') ? 'exec ' : 'no exec ', "
		"@file_get_contents('/etc/hostname') === false ? 'held ' : 'escaped ', "
		"@file_get_contents('own.txt'), ' ', ini_get('memory_limit');\n";

	reply callIn(const std::string& folder, const std::string& tool, const Json& arguments) {
		return mcpSuite::callTool(tool, Json::object({{"base", folder}}).with(arguments), "/");
	}

	// The value of the last setting, which open_basedir is to be.
	std::string folderSetting(const std::string& folder) {
		return phpSandbox::options(folder, 5).back();
	}

	void foldersAsText(testCase& test) {
		test.same("a plain folder is a quoted value", folderSetting("/a/b c"), "open_basedir=\"/a/b c\"");
		test.same("a quote has a backslash before it", folderSetting("/a\"b"), "open_basedir=\"/a\\\"b\"");
		test.same("so has a $", folderSetting("/${HOME}/$x"), "open_basedir=\"/\\${HOME}/\\$x\"");
		test.same("and a backslash", folderSetting("/a\\b\\"), "open_basedir=\"/a\\\\b\\\\\"");
		test.same("a folder php can be held to has no problem", phpSandbox::problemWith("/a\"b/${HOME}\\;c"), "");
		test.check("one with a colon has", text::contains(phpSandbox::problemWith("/a:/etc"), "colon"),
			phpSandbox::problemWith("/a:/etc"));
	}

	void foldersHeld(testCase& test) {
		if(process::find("php").empty()) return;
		for(const std::string name : {"a\"b", "${HOME}", "a$b", "a\\b", "ends\\", "a\\\"b", "a;b #c", "it's", "a\nb"}) {
			test.write(name + "/own.txt", "own");
			test.write(name + "/probe.php", PROBE);
			for(const auto& [given, value] : {std::pair<std::string, std::string>{"file", "probe.php"}, {"code", PROBE}}) {
				const reply run = callIn(test.pathOf(name), "ft_run", Json::object({{given, value}, {"hardened", true}}));
				test.check("a hardened " + given + " is held to the folder " + name,
					!run.isError && run.says("\nno exec held own 64M"), run.text);
			}
		}
	}

	// For php this folder is two, and the second is /etc.
	void foldersWithColon(testCase& test) {
		if(process::find("php").empty()) return;
		const std::string folder = test.pathOf("a:/etc");
		test.write("a:/etc/writes.php", "<?php\nfile_put_contents('ran.txt', 'x');\necho 'ran';\n");
		reply run = callIn(folder, "ft_run", Json::object({{"file", "writes.php"}, {"hardened", true}}));
		test.check("a hardened run is refused where a colon would let it out of the folder",
			run.isError && text::startsWith(run.text, "ft_run: ") && run.says("colon"), run.text);
		test.check("before anything runs", !files::exists(folder + "/ran.txt"));
		run = callIn(folder, "ft_run", Json::object({{"file", "writes.php"}}));
		test.check("a plain run takes the folder", !run.isError && run.says("\nran"), run.text);
	}

	std::string starterNote(const std::string& code) {
		mcpClient server(mcpSuite::serverOptions());
		const Json arguments = Json::object({{"code", "return; " + code}});
		return text::join("", server.notesOf("ft_run", arguments, "starts programs itself"));
	}

	void declaredNamesakes(testCase& test) {
		if(process::find("php").empty()) return;
		for(const std::string code : {"class a { function exec($sql) {} }", "class a { public function &system() {} }",
			"class a { function & popen() {} }", "class a { FUNCTION\n\tpassthru () {} }", "$a = new exec($sql);"}) {
			const std::string note = starterNote(code);
			test.check("no program is started by " + code, note.empty(), note);
		}
		for(const std::string code : {"class a { function exec($sql) { exec($sql); } }", "$a = new b(exec(\"a\"));",
			"function a() { return exec(\"a\"); }", "$new = exec(\"a\");"}) {
			test.check("one is by " + code, text::contains(starterNote(code), "itself (exec)"));
		}
	}

	// A server that finds this script as its php.
	startOptions withPhp(testCase& test, const std::string& script) {
		test.write("programs/php", "#!/bin/sh\n" + script, 0755);
		return mcpSuite::serverOptions("", {{"PATH", test.pathOf("programs") + ":" + process::environmentValue("PATH")}});
	}

	void refusedCommandLines(testCase& test) {
		test.write("a.json", "{}");
		const startOptions options = withPhp(test, "cat > /dev/null\nexit 255\n");
		const auto answerTo = [&](const std::string& code) {
			return mcpClient::callAlone("ft_run", Json::object({{"code", code}, {"base", test.folder()}}), options);
		};
		reply run = answerTo("grep foo bar.txt");
		test.check("a command line that ft_exec refuses is answered with what does its job", run.isError
			&& run.says("code is PHP, and this is a command line: grep has an ft tool: use ft_grep"), run.text);
		test.check("and not with a call of ft_exec", !run.says("ft_exec"), run.text);
		run = answerTo("jq . *.json");
		test.check("paths that only a shell puts in are looked for in the base",
			run.isError && run.says("only a shell puts paths in the place of *.json"), run.text);
		run = answerTo("jq . a.json");
		test.check("a line that ft_exec takes is answered with its call",
			run.isError && run.says("this is a command line: ft_exec command=\"jq . a.json\""), run.text);
	}

	bool isRunning(const testCase& test, const std::string& pid) {
		const std::string status = test.read("/proc/" + pid + "/stat");
		return !status.empty() && !text::contains(status, ") Z ");
	}

	// The check of this php takes 45 seconds and then says that the code is none.
	void endlessCheck(testCase& test) {
		const std::string pidFile = test.pathOf("sleeper");
		const startOptions options = withPhp(test, "case \" $* \" in\n*' -l '*)\n\tsleep 45 &\n\techo $! > '" + pidFile
			+ "'\n\twait\n\texit 255;;\nesac\necho ran as PHP\n");
		const reply run = mcpClient::callAlone("ft_run",
			Json::object({{"code", "console.log(1 + 1)"}, {"base", test.folder()}}), options);
		test.check("code that php checks for too long is left to php", !run.isError && run.says("\nran as PHP"), run.text);
		const std::string sleeper = text::trim(test.read("sleeper"));
		if(sleeper.empty()) test.stop("the check did not start");
		const bool isGone = waitFor([&]() { return !isRunning(test, sleeper); });
		test.check("and what the check started has ended", isGone);
		if(!isGone) ::kill(static_cast<pid_t>(text::toInteger(sleeper)), SIGKILL);
	}

	const testGroup GROUP("mcp", {{"folders of hardened runs as php's settings", foldersAsText},
		{"folders hardened runs are held to", foldersHeld}, {"hardened runs in a folder with a colon", foldersWithColon},
		{"names declared like program starters", declaredNamesakes},
		{"command lines as code that ft_exec refuses", refusedCommandLines}, {"code php checks for too long", endlessCheck}});
}
