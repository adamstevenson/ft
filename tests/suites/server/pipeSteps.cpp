// What a step of a pipe is given of its own beside what is piped to it, and what a loop keeps of its programs' output.
#include "process.h"
#include "serverChecks.h"

using serverChecks::atHome;

namespace {
	class pipeServer {
	public:
		explicit pipeServer(testCase& test) : server(atHome(test)) {
			test.write("own.txt", "one of its own\n");
			test.write("listed.txt", "one listed\n");
		}

		mcpClient::reply steps(const std::vector<Json>& steps) {
			return server.call("ft_pipe", Json::object({{"steps", steps}}));
		}

	private:
		mcpClient server;
	};

	// Prints "one piped"; "one named" goes by a name too.
	const Json PRINTED = Json::object({{"tool", "run"}, {"code", R"(echo "one piped\n";)"}});
	const Json NAMED = Json::object({{"tool", "run"}, {"code", R"(echo "one named\n";)"}, {"as", "named"}});
	const Json LISTED = Json::object({{"tool", "find"}, {"paths", Json::list({"."})}, {"name", "listed.txt"}});
	const Json SEARCHED = Json::object({{"tool", "grep"}, {"pattern", "one"}});
	const Json PIPED_TEXT = Json::object({{"pipe", "text"}});
	const Json PIPED_FILES = Json::object({{"pipe", "files"}});

	void filesBesidePipedOnes(testCase& test) {
		pipeServer server(test);
		for(const std::string& name : Strings{"files", "paths"}) {
			const mcpClient::reply answer =
				server.steps({LISTED, SEARCHED.with(PIPED_FILES).with(Json::object({{name, Json::list({"own.txt"})}}))});
			test.check("and piped files beside its own " + name, text::countOf(answer.text, ":1:one") == 2, answer.text);
		}
		const mcpClient::reply shown = server.steps({LISTED,
			Json::object({{"tool", "show"}, {"pipe", "files"}, {"file", "own.txt"}, {"last", 1}})});
		test.check("a range is shown of its own file and of the piped ones", shown.says("one of its own")
			&& shown.says("one listed") && shown.says("2 files, one call each"), shown.text);
		const mcpClient::reply run =
			server.steps({LISTED, Json::object({{"tool", "run"}, {"pipe", "files"}, {"file", "own.php"}})});
		test.check("and a file beside a piped one", run.says("gives a file of its own"), run.text);
		const mcpClient::reply found = server.steps({LISTED.with(Json::object({{"as", "found"}})),
			SEARCHED.with(PIPED_FILES).with(Json::object({{"files", Json::list({"{found}"})}}))});
		test.check("nor is such a name among the files one of them", found.says("1:one listed") && !found.says("{found}"),
			found.text);
	}

	void besidePipedText(testCase& test) {
		if(process::find("php").empty()) return;
		pipeServer server(test);
		const mcpClient::reply searched =
			server.steps({PRINTED, SEARCHED.with(PIPED_TEXT).with(Json::object({{"files", Json::list({"own.txt"})}}))});
		test.check("a piped text is searched beside the step's own files",
			searched.says("own.txt:1:one of its own") && searched.says("(piped):1:one piped"), searched.text);
		const mcpClient::reply given = server.steps({PRINTED,
			Json::object({{"tool", "exec"}, {"pipe", "text"}, {"command", "sort"}, {"stdin", "mine"}})});
		test.check("a stdin beside a piped one is refused",
			given.says("steps[1]: the piped input goes to exec as its stdin, and the step gives a stdin of its own"),
			given.text);
		const mcpClient::reply compared =
			server.steps({PRINTED, Json::object({{"tool", "diff"}, {"pipe", "text"}, {"file", "own.txt"}})});
		test.check("the other side of a diff is no such file", compared.says("one of its own") && compared.says("one piped"),
			compared.text);
	}

	void namedOutputs(testCase& test) {
		if(process::find("php").empty()) return;
		pipeServer server(test);
		const Json sorted = Json::object({{"tool", "exec"}, {"command", "sort"}, {"pipe", "text"}});
		for(const std::string& stdinText : Strings{"named", "{named}", "__FROM_named__"}) {
			const Json sortedNamed = sorted.with(Json::object({{"stdin", stdinText}}));
			const mcpClient::reply same = server.steps({NAMED, sortedNamed});
			test.check("but not one that names the output piped, " + stdinText, same.says("one named") && !same.says("note:"),
				same.text);
			const mcpClient::reply other = server.steps({NAMED, PRINTED, sortedNamed});
			test.check("one that names another output is", other.says(
				"steps[2]: pipe feeds exec the output of the step before it, and stdin names the saved output named"), other.text);
		}
		const mcpClient::reply unpiped =
			server.steps({NAMED, Json::object({{"tool", "exec"}, {"command", "sort"}, {"stdin", "__FROM_named__"}})});
		test.check("and without a pipe it is read as from is", unpiped.says("from:\"named\", pipe:\"text\""), unpiped.text);
	}

	void outputOfALoop(testCase& test) {
		if(process::find("php").empty()) return;
		pipeServer server(test);
		const Json wide = Json::object({{"tool", "run"},
			{"code", R"(echo str_repeat(str_repeat("x", 1023) . "\n", 10240);)"}});
		const mcpClient::reply answer = server.steps({
			Json::object({{"tool", "each"}, {"items", Json::list({"a", "b", "c"})}, {"step", wide}}),
			Json::object({{"tool", "grep"}, {"pipe", "text"}, {"pattern", "x"}, {"count", true}})});
		test.check("all the runs of a loop keep together what one may, and what is lost is said", answer.says("16384")
			&& answer.says("only the first 16MB of stdout were kept, and the " + std::to_string(14 * 1024 * 1024) + " bytes"),
			answer.text);
	}

	const testGroup GROUP("server", {{"files beside piped ones", filesBesidePipedOnes},
		{"what stands beside a piped text", besidePipedText}, {"names of piped outputs", namedOutputs},
		{"the output of a loop", outputOfALoop}});
}
