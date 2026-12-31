// What the server itself adds to an answer: the edits that a batch refused in part left out of the files it did write,
// advice on calls with a filter, a filter that is null, and the note on folded blocks in an answer cut to fit.
#include "batchCalls.h"
#include "hash.h"
#include "mcpCalls.h"

namespace {
	using batchCalls::deleting;
	using batchCalls::replacing;
	using mcpCalls::step;
	using reply = mcpClient::reply;

	constexpr std::size_t MOST_BYTES = 40500;
	const std::string REFUSED_IN_PART = "REFUSED IN PART: ";
	const std::string UNFINISHED = " is not finished";
	const Json MISSED = Json::list({replacing("nowhere", "x")});

	void writeLists(testCase& test) {
		test.write("list.txt", "alpha\nbeta\ngamma\n");
		test.write("b.txt", "one\ntwo\n");
	}

	// A batch on files of the test's folder.
	reply batch(mcpClient& server, const Json& files) {
		return server.call("ft_batch", files);
	}

	bool isRefusedInPart(const reply& run) {
		return !run.isError && text::startsWith(run.text, REFUSED_IN_PART);
	}

	void editsLeftOut(testCase& test) {
		writeLists(test);
		mcpClient server(mcpSuite::serverOptions(test.folder()));
		reply run = batch(server, Json::object({{"list.txt",
			Json::list({replacing("alpha", "ALPHA"), replacing("beta", "BETA"), replacing("gama", "GAMMA")})}}));
		test.check("a batch with a mistyped anchor is refused whole", run.isError && !run.says(UNFINISHED), run.text);

		const Json gamma = Json::list({replacing("gamma", "GAMMA")});
		run = batch(server, Json::object({{"list.txt", gamma}, {"b.txt", MISSED}}));
		test.same("one refused in part writes the other file", test.read("list.txt"), "alpha\nbeta\nGAMMA\n");
		test.check("its first line says so", isRefusedInPart(run), run.text);
		test.check("the edits it left out of the file it wrote are named after the report", run.says("\nnote: "
			+ test.pathOf("list.txt") + UNFINISHED) && run.says("left out 2 edits") && run.says("at 'alpha', 'beta';"), run.text);
		test.same("and nothing is said so of the file it refused", text::countOf(run.text, UNFINISHED), 1);

		run = batch(server, Json::object({{"list.txt", Json::list({replacing("alpha", "ALPHA")})}}));
		test.check("they are named once", !run.isError && !run.says(UNFINISHED), run.text);
	}

	void allSentAgain(testCase& test) {
		writeLists(test);
		mcpClient server(mcpSuite::serverOptions(test.folder()));
		reply run = batch(server, Json::object({{"list.txt", Json::list({deleting("alpha\n"), deleting("gama\n")})}}));
		test.check("a batch of deletes is refused whole", run.isError, run.text);

		run = batch(server, Json::object({{"list.txt", Json::list({deleting("alpha\n"), deleting("gamma\n")})},
			{"b.txt", Json::list({replacing("one", "ONE"), replacing("nowhere", "x")})}}));
		test.same("all of them are made by one refused in part", test.read("list.txt"), "beta\n");
		test.check("which names none as left out", isRefusedInPart(run) && !run.says(UNFINISHED), run.text);

		run = batch(server, Json::object({{"list.txt", Json::list({replacing("beta", "BETA")})}}));
		test.check("nor does a later edit of the file", !run.isError && !run.says(UNFINISHED), run.text);

		run = batch(server, Json::object({{"b.txt", Json::list({replacing("two", "TWO")})}}));
		test.check("the file that was refused is still unfinished",
			text::startsWith(run.text, "note: " + test.pathOf("b.txt") + UNFINISHED) && run.says("'one'"), run.text);
	}

	void filtersApart(testCase& test) {
		const std::string poll = "the same ft_ps call ran";
		mcpClient server(mcpSuite::serverOptions(test.folder()));
		const auto processes = [&](const std::string& filter) {
			return server.call("ft_ps", Json::object({{"filter", filter}}));
		};
		reply run = processes("nginx");
		test.check("a look at the processes is answered", !run.isError && !run.says(poll), run.text);
		run = processes("redis");
		test.check("one with another filter is another call", !run.isError && !run.says(poll), run.text);
		run = processes("redis");
		test.check("one with the same filter is the same", run.says(poll), run.text);
	}

	void filterInAdvice(testCase& test) {
		mcpClient server(mcpSuite::serverOptions(test.folder()));
		reply run;
		for(const std::string name : {"a.txt", "b.txt", "c.txt"}) {
			test.write(name, name + "\n");
			run = server.call("ft_exec", Json::object({{"command", "sha256sum"}, {"args", Json::list({"--tag", name})},
				{"filter", "SHA256"}}));
		}
		const std::string label = "ft_each step=";
		const std::size_t start = run.text.find(label);
		if(start == text::npos) test.stop("no ft_each call is named: " + run.text);
		const std::size_t end = run.text.find("} ", start);
		if(end == text::npos) test.stop("the step does not end: " + run.text);
		const std::size_t from = start + label.size();
		const Json advised = Json::parse(run.text.substr(from, end + 1 - from)).value;
		test.same("the advised step keeps the filter of the calls", advised["filter"], "SHA256");
		test.same("beside what else they gave", advised["command"], "sha256sum");
	}

	void nullFilter(testCase& test) {
		test.write("a.txt", "one\n");
		const auto listed = [&](const Json& filter) {
			return mcpSuite::callTool("ft_ls", Json::object({{"paths", Json::list({"."})}, {"filter", filter}}), test.folder());
		};
		reply run = listed(nullptr);
		test.check("a filter that is null is one not given", !run.isError && run.says("a.txt") && !run.says("filter"),
			run.text);
		run = listed("");
		test.check("an empty one is still refused", run.isError && run.says("filter takes a PCRE"), run.text);
	}

	// Blocks of the same five lines but for a number.
	std::string alikeClasses() {
		std::string code;
		for(int number = 1; number <= 30; number++) {
			const std::string name = "Store" + std::to_string(number);
			code += "class " + name + ":\n\tlimit = \"strict\"\n\tdef load(self):\n\t\treturn " + name + ".rows\n\n";
		}
		return code;
	}

	// Lines of uneven lengths, which do not fold.
	std::string prose() {
		std::string words;
		for(int number = 1; number <= 1500; number++) {
			words += text::repeat(hash::ofText(std::to_string(number), "md5") + " ", number % 7 + 1) + ".\n";
		}
		return words;
	}

	void foldedAndCut(testCase& test) {
		test.write("stores.py", alikeClasses());
		test.write("prose.txt", prose());
		const Json stores = step("show", {{"file", "stores.py"}});
		const Json words = step("show", {{"file", "prose.txt"}});
		const reply run = mcpSuite::callTool("ft_pipe", Json::object({{"steps", Json::list({stores, words})}}), test.folder());
		const std::string ending = text::part(run.text, -700);
		test.check("a long pipe is cut to what a reply holds", !run.isError && run.text.size() <= MOST_BYTES
			&& run.says("fit in this answer"), ending);
		test.check("its folded blocks stay folded", run.says(" blocks are alike; "), text::part(run.text, 0, 700));
		test.same("and the reply says once how to read them", text::countOf(run.text, "note: where blocks are alike, "), 1);
	}

	const testGroup GROUP("mcp", {{"edits a batch refused in part left out", editsLeftOut},
		{"edits all sent in a batch refused in part", allSentAgain}, {"calls that differ in their filter", filtersApart},
		{"a filter in an advised step", filterInAdvice}, {"a filter that is null", nullFilter},
		{"folded blocks in a pipe that is cut", foldedAndCut}});
}
