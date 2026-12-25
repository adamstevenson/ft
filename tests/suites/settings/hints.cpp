// The notes and refusals of a tool send the model to other tools. Each call here is made with every tool on, to see
// which others its answer names, and then once more for each of them, turned off: the answer is the same kind of
// answer, and names that tool no more.
#include "regex.h"
#include "settingsSuite.h"
#include "toolGroups.h"
#include "wording.h"

#include <algorithm>
#include <unistd.h>

namespace {
	struct hintedCall {
		std::string label;
		std::string tool;
		Json::Object arguments;
		// Some of the tools the answer names when they are on.
		Strings named;
		std::function<void(testCase&)> prepare = [](testCase&) {};
	};

	std::string repeated(const std::string& line, int times) {
		return text::repeat(line, times);
	}

	void writeTable(testCase& test) {
		std::string rows = "order_id,region,qty,price\n";
		for(int number = 1; number <= 30; number++) rows += std::to_string(number) + ",\"North, East\",2,3.50\n";
		test.write("orders.csv", rows);
	}

	void writeJson(testCase& test) {
		Json albums = Json::list();
		for(int number = 1; number <= 20; number++) albums.push(Json::object({{"id", number}, {"plays", number * 10}}));
		test.write("albums.json", Json::object({{"albums", albums}}).encoded(Json::PRETTY).value_or(""));
	}

	void writeLookAlikes(testCase& test) {
		for(const std::string name : {"a.tmp", "b.tmp", "notes.tmp.md"}) test.write(name, "x\n");
	}

	void writeSizes(testCase& test) {
		for(int size = 1; size <= 25; size++) test.write("raw-" + std::to_string(size) + ".cr2", repeated("x", size));
	}

	void writeFolder(testCase& test) {
		test.write("from/a.txt", "one\n");
	}

	void writeArchives(testCase& test) {
		writeFolder(test);
		for(const std::string archive : {"one.tar.gz", "two.tar.gz"}) {
			test.append("from/a.txt", "more\n");
			if(programAnswer::of({"tar", "czf", archive, "from"}).exit != 0) test.stop("cannot make " + archive);
		}
	}

	std::vector<hintedCall> readingCalls() {
		return {
			{"show of a table", "show", {{"file", "orders.csv"}}, {"table"}, writeTable},
			{"show of JSON", "show", {{"file", "albums.json"}}, {"json"}, writeJson},
			{"show of a file too large to print", "show", {{"file", "large.txt"}}, {"grep", "tally"},
				[](testCase& test) { test.write("large.txt", repeated("a line of some length\n", 150000)); }},
			{"show of a large JSON file", "show", {{"file", "large.json"}}, {"json"},
				[](testCase& test) { test.write("large.json", "[" + repeated("\"a text\",\n", 40000) + "1]\n"); }},
			{"show of a crontab", "show", {{"file", "own.cron"}}, {"cron"},
				[](testCase& test) { test.write("own.cron", "SHELL=/bin/sh\n0 9 * * * /bin/report\n"); }},
			{"show of an archive", "show", {{"file", "one.tar.gz"}}, {"archive"}, writeArchives},
			{"show of times in two zones", "show", {{"file", "times.log"}}, {"time"}, [](testCase& test) {
				test.write("times.log", "2026-03-08T01:00:00Z start\n2026-03-08T01:00:00-05:00 end\n");
			}},
			{"grep in a table", "grep", {{"pattern", "North"}, {"files", Json::list({"orders.csv"})}}, {"table"}, writeTable},
			{"grep of declarations", "grep", {{"pattern", "^function"}, {"files", Json::list({"a.php"})}}, {"outline"},
				[](testCase& test) { test.write("a.php", "<?php\nfunction a() {\n}\nfunction b() {\n}\nfunction c() {\n}\n"); }},
			{"grep in an environment", "grep", {{"pattern", "PATH"}, {"files", Json::list({"/proc/" + std::to_string(::getpid())
				+ "/environ"})}}, {"env"}},
			{"ls of names that look alike", "ls", {{"paths", Json::list({"."})}}, {"rm", "mv"}, writeLookAlikes},
			{"ls of many sizes", "ls", {{"paths", Json::list({"."})}}, {"find"}, writeSizes},
			{"stats of a column", "stats", {{"files", Json::list({"orders.csv"})}, {"field", "qty"}}, {"table"}, writeTable},
			{"tally of a column", "tally", {{"files", Json::list({"orders.csv"})}, {"field", "region"}}, {"table"}, writeTable},
			{"diff of two archives", "diff", {{"file", "one.tar.gz"}, {"against", "two.tar.gz"}}, {"archive"}, writeArchives},
			{"decode of a charset", "decode", {{"text", "abc"}, {"as", "latin1"}}, {"encoding"}},
		};
	}

	std::vector<hintedCall> changingCalls() {
		const auto writeText = [](testCase& test) { test.write("a.txt", "\tone two\n\tthree\n\tfour\n"); };
		const auto editing = [](const std::string& anchor, const std::string& with, bool isRegex) {
			return Json::Object{{"a.txt", Json::list({Json::object({{"op", "replace"}, {"anchor", anchor}, {"with", with},
				{"regex", isRegex}})})}};
		};
		return {
			{"a write over a file", "write", {{"file", "a.txt"}, {"content", "new\n"}}, {"batch"}, writeText},
			{"a write of what is there already", "write",
				{{"file", "a.txt"}, {"content", "\tone two\n\tthree\n\tfive\n"}, {"force", true}}, {"batch"}, writeText},
			{"a write in CRLF", "write", {{"file", "dos.txt"}, {"content", "one\nthree\n"}, {"force", true}}, {"encoding"},
				[](testCase& test) { test.write("dos.txt", "one\r\ntwo\r\n"); }},
			{"an anchor with other spaces", "batch", editing("    one two", "x", false), {"show"}, writeText},
			{"an anchor with a line number", "batch", editing("1:\tone two", "x", false), {"show"}, writeText},
			{"a reference to a group", "batch", editing("three", "$1three", true), {"replace"}, writeText},
			{"a pattern that covers a part", "batch", editing("one", "x", true), {"replace"}, writeText},
			{"a copy of a folder", "cp", {{"from", "from"}, {"to", "to"}}, {"diff"}, writeFolder},
			{"a move into a folder that is not there", "mv", {{"from", "from/a.txt"}, {"to", "new/a.txt"}}, {"mkdir"},
				writeFolder},
		};
	}

	std::vector<hintedCall> runningCalls() {
		const auto running = [](const std::string& command) {
			return Json::Object{{"command", command}, {"base", "."}};
		};
		const auto piping = [](const Json& steps) { return Json::Object{{"steps", steps}}; };
		return {
			{"exec of sed", "exec", running("sed s/a/b/ x"), {"batch"}},
			{"exec of awk", "exec", running("awk '{print $1}' x"), {"stats", "tally"}},
			{"exec of cat", "exec", running("cat a.txt"), {"show"}},
			{"exec of xz", "exec", running("xz a.log"), {"archive"}},
			{"exec of zcat", "exec", running("zcat a.gz"), {"show", "grep"}},
			{"exec of a shell", "exec", running("bash -c ls"), {"pipe", "each", "retry", "job", "run"}},
			{"exec of a pipeline", "exec", running("sort x | uniq"), {"pipe"}},
			{"exec of an unknown program", "exec", running("nosuchprogram"), {"run"}},
			{"a job for a shell", "job", {{"action", "start"}, {"command", "bash -c ls"}, {"base", "."}}, {"pipe"}},
			{"a port nothing listens on", "port", {{"port", 1}}, {"reach"}},
			{"ps of one process", "ps", {{"pid", static_cast<long long>(::getpid())}, {"detail", true}}, {"env"}},
			{"a pipe of folders into grep", "pipe", piping(Json::list({
				Json::object({{"tool", "find"}, {"paths", Json::list({"."})}, {"type", "d"}}),
				Json::object({{"tool", "grep"}, {"pipe", "files"}, {"pattern", "x"}})})), {"stat", "ls", "du"}, writeFolder},
		};
	}

	mcpClient::reply answered(testCase& test, const hintedCall& call, const Strings& off) {
		settingsSuite::use(test, settingsSuite::off(off));
		call.prepare(test);
		return mcpClient::callAlone("ft_" + call.tool, call.arguments);
	}

	// The tools a text names, less the one called and its steps'.
	Strings toolsNamedIn(const std::string& text, const hintedCall& call) {
		const std::string asked = Json(call.arguments).plain();
		Strings named;
		for(const std::string& tool : toolGroups::toolNames()) {
			const bool isOfTheCall = tool == call.tool || text::contains(asked, "\"tool\":\"" + tool + "\"");
			if(!isOfTheCall && settingsSuite::isNamedIn(text, tool)) named.push_back(tool);
		}
		return named;
	}

	void checkHints(testCase& test, const hintedCall& call) {
		const mcpClient::reply whole = answered(test, call, {});
		const Strings named = toolsNamedIn(whole.text, call);
		for(const std::string& tool : call.named) {
			test.check(call.label + " names ft_" + tool, text::isOneOf(tool, named), whole.text);
		}
		for(const std::string& tool : named) {
			const mcpClient::reply less = answered(test, call, {"ft_" + tool});
			test.check(call.label + " without ft_" + tool + " names it no more",
				!less.text.empty() && !settingsSuite::isNamedIn(less.text, tool), less.text);
			test.same(call.label + " without ft_" + tool + " ends as it did", less.isError, whole.isError);
		}
		if(named.size() < 2) return;
		Strings allNamed;
		for(const std::string& tool : named) allNamed.push_back("ft_" + tool);
		const mcpClient::reply least = answered(test, call, allNamed);
		test.same(call.label + " without all it names", toolsNamedIn(least.text, call), Json::list());
	}

	// Each call has a folder of its own, as some of them change what is there.
	std::vector<listedTest> testPerCall() {
		std::vector<listedTest> tests;
		for(const std::vector<hintedCall>& calls : {readingCalls(), changingCalls(), runningCalls()}) {
			for(const hintedCall& call : calls) {
				tests.push_back({"hints: " + call.label, [call](testCase& test) { checkHints(test, call); }});
			}
		}
		return tests;
	}

	// The answer to the second of two calls made in one session.
	std::string secondAnswer(testCase& test, const Strings& off, const hintedCall& call) {
		settingsSuite::use(test, settingsSuite::off(off));
		mcpClient server;
		server.call("ft_" + call.tool, call.arguments);
		return server.call("ft_" + call.tool, call.arguments).text;
	}

	// A poll is told of ft_wait, else of ft_retry, else of nothing.
	void notesOnPolling(testCase& test) {
		const hintedCall poll = {"a poll", "port", {{"port", 1}}, {}};
		const std::string told = "to wait for a change, ONE call checks until it holds: ";
		const std::string whole = secondAnswer(test, {}, poll);
		test.check("a poll is told of ft_wait", text::contains(whole, told + "ft_wait port=1"), whole);
		const std::string withoutWait = secondAnswer(test, {"ft_wait"}, poll);
		test.check("without ft_wait it is told of ft_retry", text::contains(withoutWait, told + "ft_retry step=")
			&& !settingsSuite::isNamedIn(withoutWait, "wait"), withoutWait);
		const std::string withoutBoth = secondAnswer(test, {"ft_wait", "ft_retry"}, poll);
		test.check("without either it is told of nothing",
			!withoutBoth.empty() && !text::contains(withoutBoth, "to wait for"), withoutBoth);
	}

	// The user's own words are shown as they are, though they look like the name of a tool that is off.
	void textOfTheUser(testCase& test) {
		settingsSuite::use(test, settingsSuite::off({"ft_kill"}));
		test.write("notes.txt", "ft_kill pids=[1]\nft kill\n");
		const mcpClient::reply shown = mcpClient::callAlone("ft_show", Json::object({{"file", "notes.txt"}}));
		test.check("a file that names a tool that is off is shown whole", shown.says("1:ft_kill pids=[1]\n2:ft kill"),
			shown.text);
	}

	const testGroup HINTS("settings", testPerCall());
	const testGroup GROUP("settings", {{"notes on polling", notesOnPolling},
		{"names of tools in a file", textOfTheUser}});
}
