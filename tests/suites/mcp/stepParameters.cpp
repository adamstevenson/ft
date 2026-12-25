// A step names any tool, loaded or not. Only a few tools are always loaded; a step reaches every other one with no
// ToolSearch. A guessed parameter is named in a note, and a step that failed for want of one is answered with the
// tool's parameters, the required ones marked.
#include "hash.h"
#include "mcpCalls.h"
#include "regex.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::step;

	const std::string LOG = "alpha\nbeta\n";

	void writeLog(testCase& test) {
		test.write("logs/a.log", LOG);
	}

	Strings deferredTools() {
		const std::map<long long, Json> replies = mcpSuite::converse({{"tools/list"}});
		Strings deferred;
		for(const Json& tool : replies.at(1)["result"]["tools"].items()) {
			if(!(tool["_meta"]["anthropic/alwaysLoad"] == Json(true))) deferred.push_back(tool["name"].text());
		}
		return deferred;
	}

	void stepsOfDeferredTools(testCase& test) {
		writeLog(test);
		const Strings deferred = deferredTools();
		test.check("stat, hash and du are deferred, behind ToolSearch", text::isOneOf("ft_stat", deferred)
			&& text::isOneOf("ft_hash", deferred) && text::isOneOf("ft_du", deferred), text::join(",", deferred));
		const mcpClient::reply run = basedTools(test).pipe({step("stat", {{"paths", Json::list({"logs/a.log"})}}),
			step("hash", {{"paths", Json::list({"logs/a.log"})}, {"algorithm", "md5"}}),
			step("du", {{"paths", Json::list({"logs"})}})});
		const Strings parts = text::split("\n----\n", run.text);
		test.check("independent steps naming deferred tools each run and show their output", !run.isError
			&& text::startsWith(run.text, "3 segments: 3 answered") && parts.size() == 3 && text::contains(parts[0], "a.log")
			&& text::contains(parts[1], hash::ofText(LOG, "md5")) && text::contains(parts[2], "logs"), run.text);
	}

	void missingParameters(testCase& test) {
		writeLog(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("du", {{"dir", "logs"}})});
		test.check("a step that gave a required parameter another name is told the tool's parameters, the required marked",
			run.isError && run.says("steps[0] (du): paths is required; ft_du takes no dir; its parameters are paths*, ")
			&& run.says("(* required)"), run.text);
		run = tools.pipe({step("table")});
		test.check("a step missing a required parameter is told the tool's parameters",
			run.isError && run.says("steps[0] (table): file is required; ft_table's parameters are file*, "), run.text);
		run = tools.call("ft_du", {{"dir", "logs"}});
		test.check("a direct call's refusal marks the required parameters too", run.isError && text::startsWith(run.text,
			"ft_du takes no dir, so nothing ran; its parameters are paths*, ") && run.says("(* required)"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"a", "b"})}, {"step", step("du", {{"dir", "{item}"}})}});
		test.check("an ft_each step that failed for a guessed parameter shows the tool's parameters",
			run.says("paths is required") && run.says("ft_du takes no dir; its parameters are paths*, "), run.text);
	}

	void unknownParameters(testCase& test) {
		writeLog(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("ls", {{"paths", Json::list({"logs"})}, {"bogus_option", true}})});
		test.check("a step with a parameter its tool does not take runs, and a note names it with the tool's parameters",
			!run.isError && run.says("a.log") && run.says("note: steps[0] (ls): ft_ls takes no bogus_option, so the step ran"
			" without it; its parameters are paths*, "), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"logs/a.log"})},
			{"step", step("stat", {{"paths", Json::list({"{item}"})}, {"verbose", true}})}});
		test.check("ft_each runs a step with a parameter its tool does not take, naming it once", !run.isError
			&& text::startsWith(run.text, "1 item: 1 ok")
			&& text::countOf(run.text, "ft_stat takes no verbose, so the step ran without it") == 1, run.text);
		run = tools.call("ft_retry", {{"step", step("stat", {{"paths", Json::list({"logs/a.log"})}, {"verbose", true}})}});
		test.check("ft_retry names a parameter its step's tool does not take", !run.isError
			&& text::startsWith(run.text, "succeeded on attempt 1")
			&& run.says("note: ft_stat takes no verbose, so the step ran without it"), run.text);
	}

	// A step's values are read as those of a direct call are.
	void valuesOfSteps(testCase& test) {
		writeLog(test);
		const basedTools tools(test);
		for(const Json& files : {Json("logs/a.log"), Json(R"(["logs/a.log"])"), Json::list({"logs/a.log"})}) {
			mcpClient::reply run = tools.pipe({step("show", {{"files", files}})});
			test.check("a show step takes files=" + files.plain(), !run.isError && run.says("1:alpha"), run.text);
			run = tools.pipe({step("ls", {{"paths", files}})});
			test.check("and an ls step such paths", !run.isError && run.says("a.log"), run.text);
		}
		mcpClient::reply run = tools.call("ft_each", {{"items", Json::list({"logs/a.log"})},
			{"step", step("show", {{"files", "{item}"}, {"end", "1"}})}});
		test.check("and so does the step of ft_each", text::startsWith(run.text, "1 item: 1 ok"), run.text);
		run = tools.call("ft_each", {{"items", Json::list({"2"})},
			{"step", step("show", {{"file", "logs/a.log"}, {"start", "{item}"}})}});
		test.check("whose items may be numbers", text::startsWith(run.text, "1 item: 1 ok"), run.text);
		run = tools.pipe({step("ls", {{"paths", "logs"}}), step("ls", {{"paths", "logs"}, {"limit", "few"}})});
		test.check("a value of another type is refused before any step runs",
			run.isError && run.text == "steps[1]: limit is a number, not \"few\"", run.text);
	}

	void otherNamesInSteps(testCase& test) {
		writeLog(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("hash", {{"paths", Json::list({"logs/a.log"})}, {"algo", "md5"}})});
		test.check("a step reads a common other name as the tool's own, as a direct call does", !run.isError
			&& run.says(hash::ofText(LOG, "md5")) && run.says("read algo as algorithm, the name ft_hash gives it"), run.text);
		run = tools.pipe({step("wait", {{"file", "logs/a.log"}, {"pattern", "never there"}, {"timeout", 0.2}})});
		test.check("a wait step given a file and a pattern waits for that line, not for the file",
			run.says("no line matched 'never there'") && run.says("read pattern as line"), run.text);
		test.write("docs/readme.md", "a\r\n");
		test.write("logs/b.log", "alpha\ngamma\n");
		test.write("logs/took.log", "4\n5\n");
		run = tools.pipe({step("diff", {{"a", "logs/a.log"}, {"b", "logs/b.log"}}),
			step("stats", {{"file", "logs/took.log"}, {"stats", "sum"}}), step("encoding", {{"files", Json::list({"docs"})}})});
		test.check("steps with the guessed names all answer, and ft_encoding walks the folder", !run.isError
			&& text::startsWith(run.text, "3 segments: 3 answered") && regex::matches("~sum\\s+9~", run.text)
			&& run.says("docs/readme.md: ASCII; no BOM; CRLF line endings (1)")
			&& run.says("steps[0] (diff): read a as file"), run.text);
	}

	const testGroup GROUP("mcp", {{"steps of deferred tools", stepsOfDeferredTools},
		{"parameters a step misses", missingParameters}, {"parameters a step does not take", unknownParameters},
		{"values of steps", valuesOfSteps}, {"other names in steps", otherNamesInSteps}});
}
