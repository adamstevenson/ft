// What ft-mcp --sandbox tells the model of the places it can read and write, and that it takes one project.
#include "encoding.h"
#include "files.h"
#include "sandboxChecks.h"

using sandboxChecks::serverIn;

namespace {
	std::string instructionsOf(mcpClient& server) {
		return server.request("initialize", Json::object())["result"]["instructions"].text();
	}

	// The path told for the temporary folder; '' when there is none.
	std::string temporaryIn(const testCase& test, const std::string& words) {
		const std::size_t start = words.find(test.pathOf("temporary") + "/ft-sandbox-");
		const std::size_t end = words.find(" ($TMPDIR) can be written");
		if(start == std::string::npos || end == std::string::npos || end < start) return "";
		return words.substr(start, end - start);
	}

	void readableFolders(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		test.write("home/lib/code.txt", "a library\n");
		test.makeFolder("home/more");
		mcpClient server = serverIn(test, {"--read", "~/lib", "--read", "~/more"});
		const std::string words = instructionsOf(server);
		test.check("the folders of --read are named", text::contains(words,
			"can be written; " + test.pathOf("home/lib") + ", " + test.pathOf("home/more") + " can be read"), words);
		test.check("and what else can be read",
			text::contains(words, " can be read, else only system folders and those on PATH; "), words);
		const mcpClient::reply shown = server.call("ft_show", Json::object({{"file", test.pathOf("home/lib/code.txt")}}));
		test.check("a file in such a folder is read", shown.says("a library"), shown.text);

		mcpClient without = serverIn(test);
		const std::string fewer = instructionsOf(without);
		test.check("without --read no folder is named", text::contains(fewer,
			"can be written; else only system folders and those on PATH can be read; "), fewer);
	}

	// Claude Code keeps 2048 characters. The folders of a test have longer paths than most, so what is measured is the
	// room the words leave for the paths: a project, the temporary folder and a folder to read.
	void lengths(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		test.makeFolder("home/lib");
		for(const Strings& options : std::vector<Strings>{{"--read", "~/lib"}, {"--read", "~/lib", "--network"}}) {
			mcpClient server = serverIn(test, options);
			const std::string words = instructionsOf(server);
			const std::string temporary = temporaryIn(test, words);
			const std::size_t paths = encoding::length(test.pathOf("home/project") + temporary + test.pathOf("home/lib"));
			const std::size_t characters = encoding::length(words);
			test.check("with " + text::join(" ", options) + " the instructions leave room for paths",
				!temporary.empty() && characters > paths && characters - paths < 2048 - 90,
				std::to_string(characters) + " characters, " + std::to_string(paths) + " of them paths");
		}
	}

	void temporaryFolder(testCase& test) {
		if(!sandboxChecks::isPossible(test)) return;
		mcpClient server = serverIn(test);
		const std::string words = instructionsOf(server);
		const std::string named = temporaryIn(test, words);
		test.check("the temporary folder is named by its path", !named.empty(), words);
		if(named.empty()) return;
		const std::string made = named + "/made";
		const mcpClient::reply answer = server.call("ft_mkdir", Json::object({{"paths", Strings{made}}}));
		test.check("and a tool can write there", !answer.isError && files::isFolder(made), answer.text);
	}

	void secondProject(testCase& test) {
		const std::string project = sandboxChecks::makeProject(test);
		test.makeFolder("home/other");
		const std::string refusal = "--sandbox is given twice; --write adds a folder";
		const std::vector<Strings> calls = {{"--sandbox", project, "--sandbox", test.pathOf("home/other")},
			{"--sandbox", project, "--sandbox"}, {"--sandbox", "--network", "--sandbox", project}};
		for(const Strings& options : calls) {
			Strings command = options;
			command.insert(command.begin(), builtPrograms::path("ft-mcp"));
			const programAnswer answer = programAnswer::of(command,
				{.input = mcpClient::line(1, "initialize") + "\n", .folder = project});
			const std::string label = text::join(" ", options);
			test.check(label + " does not start", answer.exit == 1 && answer.complains(refusal), answer.all());
			test.check(label + " is said to the client",
				text::contains(answer.json()["error"]["message"].text(), refusal), answer.output);
		}
	}

	const testGroup GROUP("sandbox", {{"the readable folders are told", readableFolders},
		{"the length of the instructions", lengths},
		{"the temporary folder is told", temporaryFolder}, {"a second project is refused", secondProject}});
}
