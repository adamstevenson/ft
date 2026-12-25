// The names of arguments: a guessed one is refused, not ignored, a common other name runs with a note that names the
// mapping, and a refusal speaks of parameters.
#include "fakeServers.h"
#include "files.h"
#include "hash.h"
#include "mcpCalls.h"
#include "regex.h"

#include <unistd.h>

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;
	using mcpSuite::callTool;

	const Json ABC = Json::list({"abc.txt"});

	void writeAbc(testCase& test) {
		test.write("abc.txt", "abc");
	}

	void writeTree(testCase& test) {
		test.write("tree/.hidden", "needle\n");
		test.write("tree/sub/deep.txt", "first\nneedle\n");
		test.makeFolder("tree/empty");
	}

	// A model that calls a tool before loading its schema guesses parameter names. Ignored, a guess would run a different
	// call that looks like an answer; refused, the reply names the parameters and Claude Code adds the schema.
	void guessedNames(testCase& test) {
		test.write("guess.json", R"({"a": {"b": [1, 2, 3]}})");
		const std::string file = test.pathOf("guess.json");
		mcpClient::reply run = callTool("ft_json", Json::object({{"file", file}, {"query", ".a.b[1]"}}));
		test.check("a guessed parameter name is refused, naming it and the real ones",
			run.isError && run.says("query") && run.says("path") && !run.says("array of"), run.text);
		run = callTool("ft_json", Json::object({{"file", file}, {"path", "a.b[1]"}}));
		test.check("the same call with the real parameter answers", !run.isError && run.says("2"), run.text);
		run = basedTools(test).call("ft_show", {{"file", "guess.json"}});
		test.check("base is taken by every tool", !run.isError, run.text);
		const Json edit = Json::object({{"op", "replace"}, {"anchor", "\"b\""}, {"with", "\"c\""}});
		run = callTool("ft_batch", Json::object({{file, Json::list({edit})}}));
		test.check("ft_batch, keyed by file path, is not checked for unknown names", !run.isError, run.text);
	}

	void pathsAndFiles(testCase& test) {
		writeAbc(test);
		test.write("gone.txt", "x");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_hash", {{"files", ABC}, {"algo", "md5"}});
		test.check("ft_hash takes files for paths with no note, the shared rule, and algo as algorithm with one", !run.isError
			&& run.says(hash::ofText("abc", "md5")) && !run.says("read files as paths")
			&& run.says("note: read algo as algorithm, the name ft_hash gives it"), run.text);
		run = tools.call("ft_stat", {{"files", ABC}});
		test.check("ft_stat takes files for paths", !run.isError && run.says("abc.txt") && !run.says("note:"), run.text);
		run = tools.call("ft_grep", {{"pattern", "abc"}, {"paths", ABC}});
		test.check("ft_grep takes paths for files", !run.isError && run.says(" in abc.txt\n1:abc"), run.text);
		run = tools.call("ft_ls", {{"files", ABC}, {"paths", Json::list({"gone.txt"})}});
		test.check("a call that gives both paths and files gets both",
			!run.isError && run.says("abc.txt") && run.says("gone.txt"), run.text);
		run = tools.pipe({step("find", {{"files", Json::list({"."})}, {"name", "abc.txt"}})});
		test.check("a pipe step takes files for paths too", !run.isError && run.says("abc.txt"), run.text);
		run = tools.call("ft_rm", {{"paths", Json::list({"gone.txt"})}});
		test.check("ft_rm takes paths for files", !run.isError && !files::isFile("gone.txt"), run.text);
	}

	void droppedOptions(testCase& test) {
		writeAbc(test);
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_find",
			{{"paths", Json::list({"."})}, {"name", "abc.txt"}, {"recursive", true}});
		test.check("ft_find drops recursive=true, which it always does, saying so",
			!run.isError && run.says("abc.txt") && run.says("note: dropped recursive=true"), run.text);
		run = tools.call("ft_hash", {{"paths", Json::list({"tree"})}, {"recursive", "true"}});
		test.check("ft_hash drops recursive=true, which it always does, saying so", !run.isError
			&& run.says("tree/sub/deep.txt") && run.says("note: dropped recursive=true: ft_hash always"), run.text);
		run = tools.call("ft_ls", {{"paths", Json::list({"tree"})}, {"all", true}});
		test.check("ft_ls drops all=true, since it lists hidden files already", !run.isError && run.says("tree/.hidden")
			&& run.says("note: dropped all=true: ft_ls always lists hidden files"), run.text);
		run = tools.call("ft_grep", {{"pattern", "needle"}, {"files", Json::list({"tree"})}});
		test.check("ft_grep searches a folder without recursive=true, saying so", !run.isError
			&& run.says("tree/sub/deep.txt:2:needle") && run.says("note: searched every file below tree"), run.text);
	}

	void processesAndPorts(testCase& test) {
		mcpClient::reply run = callTool("ft_ps", Json::object({{"filter", "no-such-process-" + std::to_string(::getpid())}}));
		test.check("ft_ps filter is the shared output filter, not another name for pattern", !run.isError
			&& regex::matches("~\\nfilter kept \\d+ of \\d+ lines~", run.text) && !run.says("read filter as pattern"), run.text);
		run = callTool("ft_port", Json::object({{"port", loopbackSocket::unusedPort()}, {"host", "localhost"}}));
		test.check("ft_port drops host=localhost, its only host, saying so",
			!run.isError && run.says("nothing listening") && run.says("note: dropped host"), run.text);
		run = callTool("ft_port", Json::object({{"port", 80}, {"host", "example.com"}}));
		test.check("ft_port still refuses a remote host",
			run.isError && text::startsWith(run.text, "ft_port takes no host"), run.text);
	}

	void refusals(testCase& test) {
		writeAbc(test);
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_hash", {{"paths", ABC}, {"digest", "md5"}});
		test.check("a name that is no declared synonym is still refused",
			run.isError && text::startsWith(run.text, "ft_hash takes no digest"), run.text);
		run = tools.call("ft_hash", {{"paths", Json::list({"tree"})}, {"as", "before"}});
		test.check("as= outside ft_pipe is told where it belongs and what compares a folder before and after", run.isError
			&& run.says("as= saves an output inside one ft_pipe call only")
			&& run.says("ft_snapshot action=\"save\""), run.text);
		run = tools.call("ft_wait", {{"file", "abc.txt"}, {"port", 80}});
		test.check("ft_wait with two conditions names the two it was given, as parameters", run.isError
			&& run.says("one condition, not file and port together") && !run.says("--"), run.text);
		run = tools.call("ft_wait", {{"file", "abc.txt"}, {"timeout", -1}});
		test.check("a refusal names the parameter, not the flag of the command line",
			run.isError && run.says("timeout takes 0 to 600 seconds") && !run.says("--timeout"), run.text);
		run = tools.call("ft_show", {{"file", "abc.txt"}, {"from", "/abc/"}, {"to", "/nowhere/"}});
		test.check("and so does one of ft_show", run.isError && run.says("after the from line"), run.text);
		const Json renaming = Json::object({{"name", "abc.txt"}, {"to", "tree/"}});
		run = tools.call("ft_mv", {{"regex", "\\.txt$"}, {"moves", Json::list({renaming})}});
		test.check("an entry of moves with other fields is told the two it takes, and how to move by a rule",
			run.isError && text::startsWith(run.text,
				"moves[0] takes {from, to}, not {name, to}; to move by a rule, from=\"<folder>\" with name or regex"), run.text);
		run = tools.call("ft_hash", {{"check", "tree/SUMS"}});
		test.check("ft_hash check names the manifest path it resolved",
			run.isError && run.says("cannot read the manifest " + tools.base() + "/tree/SUMS"), run.text);
	}

	void plainMeaning(testCase& test) {
		writeAbc(test);
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_wait", {{"file", "abc.txt"}, {"change", true}, {"timeout", 0.2}});
		test.check("ft_wait file= with change=true waits for that file to change", !run.isError
			&& text::startsWith(run.text, "timed out after 0.2s")
			&& run.says("note: read file with change=true as change=\"abc.txt\""), run.text);
		const Json reads = Json::list({Json::object({{"file", "abc.txt"}, {"bytes", "1-2"}}),
			Json::object({{"file", "tree/.hidden"}})});
		run = tools.call("ft_show", {{"hex", true}, {"reads", reads}});
		test.check("ft_show hex beside reads applies to every read",
			!run.isError && run.says("|ab|") && run.says("|needle.|"), run.text);
	}

	void pathsWithCommas(testCase& test) {
		writeAbc(test);
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_ls", {{"paths", "abc.txt, tree/sub"}});
		test.check("several paths in one text with commas are read as the list they are",
			!run.isError && run.says("abc.txt") && run.says("tree/sub/deep.txt"), run.text);
		run = tools.call("ft_du", {{"paths", "abc.txt,nowhere"}});
		test.check("and when a part is missing the refusal says to send a list",
			run.isError && run.says("send several as a list, [\"abc.txt\",\"nowhere\"]"), run.text);
		test.write("tree/a,b", "one name");
		run = tools.call("ft_stat", {{"base", test.pathOf("tree")}, {"paths", "a,b"}});
		test.check("a name that holds a comma is still one path",
			!run.isError && text::startsWith(run.text, "a,b: a file of 8 bytes"), run.text);
	}

	void baseOfAStep(testCase& test) {
		if(process::find("php").empty()) return;
		writeTree(test);
		const basedTools tools(test);
		const std::string code = "echo getcwd();";
		const mcpClient::reply run = tools.pipe({step("run", {{"code", code}, {"base", "."}}),
			step("run", {{"code", code}, {"base", "tree/sub"}})});
		test.check("a step's relative base is under the pipe's",
			!run.isError && run.says("\n" + tools.base() + "\n") && run.says(tools.base() + "/tree/sub"), run.text);
	}

	void relativeBase(testCase& test) {
		test.write("sub/d/a.json", "{}");
		const Json arguments = Json::object({{"base", "sub"}, {"paths", Json::list({"d"})}});
		const mcpSuite::session session = mcpSuite::stdioSession(
			{mcpClient::line(1, "initialize"), mcpSuite::callLine(2, "ft_ls", arguments)}, test.folder());
		const std::string listed = session.reply(1).text;
		test.check("a relative base resolves against the session directory",
			text::contains(listed, "a.json"), listed + session.errors);
	}

	// The names Claude Fable 5.1 guessed for steps it wrote with no schema in front of it.
	void otherNames(testCase& test) {
		writeAbc(test);
		test.write("new.txt", "abd");
		test.write("nums.txt", "1\n2\n3\n");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_diff", {{"a", "abc.txt"}, {"b", "new.txt"}});
		test.check("ft_diff reads a as file and b as against, saying so", !run.isError
			&& text::startsWith(run.text, "abc.txt and new.txt differ")
			&& run.says("note: read a as file, the name ft_diff gives it")
			&& run.says("note: read b as against, the name ft_diff gives it"), run.text);
		run = tools.call("ft_stats", {{"file", "nums.txt"}, {"stats", "sum"}});
		test.check("ft_stats reads file as files, saying so", !run.isError && regex::matches("~sum\\s+6~", run.text)
			&& run.says("note: read file as files, the name ft_stats gives it"), run.text);
	}

	void namesOfArchive(testCase& test) {
		writeAbc(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_archive", {{"action", "create"}, {"archive", "pack.tar"}, {"paths", ABC}});
		test.check("an archive to list is made", !run.isError && files::isFile("pack.tar"), run.text);
		run = tools.call("ft_archive", {{"file", "pack.tar"}, {"list", true}});
		test.check("ft_archive reads file as archive and list=true as action=\"list\", saying so", !run.isError
			&& text::startsWith(run.text, "pack.tar holds 1 file")
			&& run.says("note: read file as archive, the name ft_archive gives it")
			&& run.says("note: read list=true as action=\"list\", the way ft_archive takes it"), run.text);
		run = tools.call("ft_archive", {{"action", "list"}, {"archive", "pack.tar"}, {"list", true}});
		test.check("list=true is no action where action is given",
			run.isError && text::startsWith(run.text, "ft_archive takes no list"), run.text);
	}

	const testGroup GROUP("mcp", {{"guessed names", guessedNames}, {"paths and files", pathsAndFiles},
		{"options that change nothing", droppedOptions}, {"names of ft_ps and ft_port", processesAndPorts},
		{"refusals speak of parameters", refusals}, {"calls whose meaning is plain", plainMeaning},
		{"paths with commas", pathsWithCommas}, {"the base of a step", baseOfAStep},
		{"a relative base", relativeBase}, {"other names", otherNames},
		{"names of ft_archive", namesOfArchive}});
}
