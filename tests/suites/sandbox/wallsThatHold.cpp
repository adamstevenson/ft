// What must not move the walls of a sandbox: links in a place that a program inside can write, a file of settings that
// is replaced while it runs, and the end of the process that started it.
#include "fail.h"
#include "files.h"
#include "process.h"
#include "sandboxChecks.h"
#include "testEnvironment.h"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

using sandboxChecks::serverIn;
using sandboxChecks::shellCall;
using sandboxChecks::tries;

namespace {
	const std::vector<int> DENIED = {EACCES};

	std::function<long()> reading(const std::string& path) {
		return [path]() { return static_cast<long>(::open(path.c_str(), O_RDONLY | O_CLOEXEC)); };
	}

	// What a program prints in a sandbox with these walls, then what it says on stderr.
	std::string printedInside(const sandbox::walls& walls, const Strings& command) {
		const process::result ran = process::runCopy([&]() {
			return sandbox::supervise([&](const std::string& temporaryFolder) {
				sandbox::confine(walls, temporaryFolder);
				const process::result inside = process::run({.command = command});
				console::out(inside.output);
				console::err(inside.errors);
				return inside.exit;
			});
		}, "");
		return ran.output + ran.errors;
	}

	void searchOnPath(const testCase& test, const Strings& names) {
		std::string path;
		for(const std::string& name : names) path += test.pathOf(name) + ":";
		testEnvironment::set("PATH", path + process::environmentValue("PATH"));
	}

	void linksBesidePrograms(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		const std::string home = test.pathOf("home");
		for(const char* folder : {"home/project/bin", "written/bin", "kit/bin", "kit/libexec"}) test.makeFolder(folder);
		for(const char* file : {"away/file", "beyond/file", "far/file", "kit/libexec/file", "kit/bin/file"}) {
			test.write(file, "x");
		}
		test.makeLink(home, "home/project/lib");
		test.makeLink(test.pathOf("away"), "written/lib");
		test.makeLink(test.pathOf("beyond"), "home/project/tools");
		test.makeLink(project + "/tools", "current");
		test.makeLink(test.pathOf("far"), "kit/lib");
		test.makeLink(home, "kit/lib64");
		test.makeLink("libexec", "kit/include");
		searchOnPath(test, {"home/project/bin", "written/bin", "home/project/tools", "current", "kit/bin"});
		tries inside(test, {.folder = project, .writable = {test.pathOf("written")}});
		const std::vector<std::pair<std::string, std::string>> closed = {
			{"the home folder by a link in the project", "home/secret"},
			{"a folder by a link in a writable place", "away/file"},
			{"a folder on PATH by a link in the project", "beyond/file"},
			{"a folder by a link beside programs", "far/file"}};
		const std::vector<std::pair<std::string, std::string>> open = {{"a folder on PATH", "kit/bin/file"},
			{"a folder beside it", "kit/libexec/file"}, {"a link to one beside it", "kit/include/file"}};
		for(const auto& places : {closed, open}) {
			for(const auto& [name, file] : places) inside.add(name, reading(test.pathOf(file)));
		}
		inside.run();
		for(const auto& [name, file] : closed) inside.refused(name, DENIED);
		for(const auto& [name, file] : open) inside.allowed(name);
	}

	void replacedGitSettings(testCase& test) {
		if(!sandboxChecks::isPossible(test) || process::find("git").empty()) return;
		test.write("home/.gitconfig", "[user]\n\tname = Someone\n");
		mcpClient server = serverIn(test);
		const Json asked = shellCall(test, "git config user.name");
		const mcpClient::reply before = server.call("ft_exec", asked);
		test.check("git finds the user's name", before.says("Someone"), before.text);
		test.write("home/new", "[user]\n\tname = Another\n");
		test.check("the settings are replaced", files::rename(test.pathOf("home/new"), test.pathOf("home/.gitconfig")));
		const mcpClient::reply after = server.call("ft_exec", asked);
		test.check("and still finds it when the file was replaced", after.says("Someone"), after.text);
	}

	std::string gitSettingInside(const sandbox::walls& walls, const std::string& name) {
		return text::trim(printedInside(walls, {"git", "config", name}));
	}

	void bothGitSettings(testCase& test) {
		if(!sandboxChecks::isPossible(test) || process::find("git").empty()) return;
		const std::string project = sandboxChecks::makeProject(test);
		const std::string both = "[test]\n\tboth = ";
		test.write("home/.gitconfig", both + "last\n");
		test.write("home/.config/git/config", both + "first\n\tusual = yes");
		test.write("config/git/config", both + "first\n\tnamed = yes");
		testEnvironment::set("XDG_CONFIG_HOME", "config");
		test.same("~/.config/git/config counts", gitSettingInside({.folder = project}, "test.usual"), "yes");
		test.same("and ~/.gitconfig after it", gitSettingInside({.folder = project}, "test.both"), "last");
		testEnvironment::set("XDG_CONFIG_HOME", test.pathOf("config"));
		test.same("the one below XDG_CONFIG_HOME counts", gitSettingInside({.folder = project}, "test.named"), "yes");
		test.same("in place of the usual one", gitSettingInside({.folder = project}, "test.usual"), "");
		test.write("own", both + "own\n");
		testEnvironment::set("GIT_CONFIG_GLOBAL", test.pathOf("own"));
		test.same("one the user names counts", gitSettingInside({.folder = project}, "test.both"), "own");
		test.same("alone", gitSettingInside({.folder = project}, "test.named"), "");
		test.makeLink(test.pathOf("own"), "home/project/named");
		testEnvironment::set("GIT_CONFIG_GLOBAL", project + "/named");
		test.same("but none by a link in the project", gitSettingInside({.folder = project}, "test.both"), "");
	}

	void gitIncludes(testCase& test) {
		if(!sandboxChecks::isPossible(test) || process::find("git").empty()) return;
		const std::string project = sandboxChecks::makeProject(test);
		// As from a program inside, which has no part in what is above the project.
		const programAnswer made = programAnswer::of({"git", "init", "-q", project});
		test.check("there is a repository", made.exit == 0, made.all());
		const Strings names = {"plain", "quoted", "same-line", "home", "absolute", "here", "elsewhere"};
		for(const std::string& name : names) {
			test.write("home/more/" + name + " #1.inc", "[test]\n\t" + name + " = yes\n");
		}
		test.write("home/.gitconfig",
			"\xEF\xBB\xBF# path = a comment\n"
			"[include] path = \"more/same-line #1.inc\" ; and a comment\n"
			"[Include]\n\tPath = more/plain\" #1\".inc  \r\n"
			"\tpath = \"mo\\\n"
			"re/quoted #1.inc\"\n"
			"\tpath = \"~/more/home #1.inc\"\n"
			"\tpath = \"" + test.pathOf("home/more/absolute #1.inc") + "\"\n"
			"[includeIf \"gitdir:./project/\"]\n\tpath = \"more/here #1.inc\"\n"
			"[includeIf \"gitdir:./other/\"]\n\tpath = \"more/elsewhere #1.inc\"\n"
			"[test]\n\tpath = more/plain\n");
		const sandbox::walls walls = {.folder = project, .readable = {test.pathOf("home/more")}};
		for(const std::string& name : names) {
			std::string expected = "yes";
			if(name == "elsewhere") expected = "";
			test.same("the include " + name, gitSettingInside(walls, "test." + name), expected);
		}
		test.same("a path that is no include stays", gitSettingInside(walls, "test.path"), "more/plain");
	}

	std::string cacheInside(const sandbox::walls& walls) {
		return text::trim(printedInside(walls, {"/bin/sh", "-c", "echo \"$XDG_CACHE_HOME\""}));
	}

	void keptPlaces(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		for(const std::string& cache : {project + "/cache", project + "/not/there/yet"}) {
			testEnvironment::set("XDG_CACHE_HOME", cache);
			test.same("a cache in the project stays", cacheInside({.folder = project}), cache);
		}
		testEnvironment::set("XDG_CACHE_HOME", "cache");
		const std::string unnamed = cacheInside({.folder = project});
		test.check("one that is not absolute moves", text::contains(unnamed, "/ft-sandbox-"), unnamed);
		test.makeFolder("disk/cache");
		test.makeLink(test.pathOf("disk/cache"), "home/.cache");
		testEnvironment::unset("XDG_CACHE_HOME");
		const std::string cache = test.pathOf("home/.cache");
		test.same("a cache that is a link is let in", cacheInside({.folder = project, .writable = {cache}}), cache);
		const std::string moved = cacheInside({.folder = project});
		test.check("and moves when it is not", text::contains(moved, "/ft-sandbox-"), moved);
		test.makeLink(test.pathOf("disk"), "home/project/out");
		testEnvironment::set("XDG_CACHE_HOME", project + "/out/cache");
		const std::string outside = cacheInside({.folder = project});
		test.check("as does one behind a link that leads out", text::contains(outside, "/ft-sandbox-"), outside);
	}

#ifdef __linux__
	void killedStarter(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		const std::string project = sandboxChecks::makeProject(test);
		startedProgram starter([&]() {
			return process::runCopy([&]() {
				return sandbox::supervise([&](const std::string& temporaryFolder) {
					sandbox::confine({.folder = project}, temporaryFolder);
					// The first one has left its session and its parent.
					return process::run({.command = {"/bin/sh", "-c",
						"setsid sleep 60 > /dev/null 2>&1 & echo $! > left; echo $$ > waits; sleep 60"}}).exit;
				});
			}, "").exit;
		});
		const auto pidIn = [&](const std::string& name) {
			return static_cast<pid_t>(text::toInteger(test.read("home/project/" + name)));
		};
		const auto folders = [&]() { return files::matching(files::temporaryFolder() + "/ft-sandbox-*"); };
		const bool runs = waitFor([&]() { return pidIn("left") > 1 && pidIn("waits") > 1; }, 30);
		test.check("the programs run", runs && ::kill(pidIn("left"), 0) == 0);
		test.same("in a sandbox", folders().size(), 1);
		if(!runs) return;
		starter.signal(SIGKILL);
		starter.ending();
		for(const char* name : {"left", "waits"}) {
			const pid_t pid = pidIn(name);
			const bool isGone = waitFor([&]() { return ::kill(pid, 0) != 0; }, 15);
			test.check(std::string("the program that ") + name + " ends with the one that started the sandbox", isGone);
			if(!isGone) ::kill(pid, SIGKILL);
		}
		test.check("and the temporary folder goes", waitFor([&]() { return folders().empty(); }, 15));
	}

	const testGroup LINUX_ONLY("sandbox", {{"a sandbox whose starter is killed", killedStarter}});
#endif

	const testGroup GROUP("sandbox", {{"links beside programs", linksBesidePrograms},
		{"git settings that are replaced", replacedGitSettings}, {"both git settings", bothGitSettings},
		{"includes of git settings", gitIncludes}, {"places programs keep", keptPlaces}});
}
