// Which files a pipe:"files" step reads out of what the step before printed.
#include "basedCalls.h"
#include "programAnswer.h"
#include "regex.h"

namespace {
	using basedCalls::callInBase;
	using basedCalls::pipeInBase;
	using basedCalls::step;
	using reply = mcpClient::reply;

	const Json SHOWN = step("show", {{"pipe", "files"}});

	Json python(const std::string& code) {
		return step("exec", {{"command", "python3"}, {"args", Json::list({"-c", code})}});
	}

	Json with(const Json& given, const std::string& name, const Json& value) {
		return given.with(Json::object({{name, value}}));
	}

	void writeTwo(testCase& test) {
		test.write("one.txt", "first words\n");
		test.write("two.txt", "second words\n");
	}

	bool showsOne(const reply& run) {
		return !run.isError && run.says("— 1 file in") && run.says("first words");
	}

	void errorsOfPrograms(testCase& test) {
		writeTwo(test);
		const reply run = pipeInBase({python("import sys\nprint('one.txt')\nprint('two.txt: skipped', file=sys.stderr)"),
			SHOWN});
		test.check("a file named on stderr is not handed on", showsOne(run) && !run.says("second words"), run.text);
	}

	void foldersOfPrograms(testCase& test) {
		test.write("LICENSE", "outer words\n");
		test.write("inner/LICENSE", "inner words\n");
		const Json listing = with(python("print('LICENSE')"), "base", "inner");
		const auto showsInner = [](const reply& run) {
			return !run.isError && run.says("inner words") && !run.says("outer words");
		};
		reply run = pipeInBase({listing, SHOWN});
		test.check("a name is looked for in the folder the program ran in", showsInner(run), run.text);
		run = pipeInBase({with(listing, "as", "names"), with(SHOWN, "from", "names")});
		test.check("that of a saved output too", showsInner(run), run.text);
		run = pipeInBase({listing, step("grep", {{"pipe", "text"}, {"pattern", "LIC"}}), SHOWN});
		test.check("and one that a search of the output kept", showsInner(run), run.text);
	}

	std::string repositoryWith(testCase& test, const std::string& name) {
		const std::string repository = mcpSuite::committedRepository(test, "<?php\n");
		test.write(repository + "/" + name, "first words\n");
		const programAnswer added = programAnswer::ofShell("git add -A", {.folder = repository});
		if(added.exit != 0) test.stop("cannot add to the repository: " + added.all());
		return repository;
	}

	void namesFromTheTop(testCase& test) {
		const std::string repository = repositoryWith(test, "deep/one.txt");
		const Json names = step("git", {{"dir", "deep"}, {"args", Json::list({"diff", "--cached", "--name-only"})}});
		const reply run = mcpSuite::callPipe(Json::list({names, SHOWN}), repository);
		test.check("names that git gives from the top of the repository are found under the base", showsOne(run), run.text);
	}

	void dataWithoutAList(testCase& test) {
		writeTwo(test);
		test.write("my words.txt", "spaced words\n");
		test.write("names.json", R"({"name": "one.txt"})");
		const Json printing = python("print('one.txt')");
		struct source {
			std::string kind;
			std::vector<Json> steps;
		};
		const std::vector<source> sources = {
			{"json", {step("json", {{"file", "names.json"}, {"path", "name"}})}},
			{"tally", {printing, step("tally", {{"pipe", "text"}})}},
			{"each", {step("each", {{"items", Json::list({"one"})}, {"step", python("print('{item}.txt')")}})}},
			{"retry", {step("retry", {{"step", printing}})}},
			{"a grep of piped text", {python("print('one.txt\\ntwo.txt')"),
				step("grep", {{"pipe", "text"}, {"pattern", "one"}})}},
		};
		for(const source& from : sources) {
			Json::List steps(from.steps.begin(), from.steps.end());
			steps.push_back(SHOWN);
			const reply run = callInBase("ft_pipe", Json::object({{"steps", Json(steps)}}));
			test.check("the files named in the data of " + from.kind + " are read", showsOne(run), run.text);
		}
		reply run = pipeInBase({python("print('my words.txt')"), step("tally", {{"pipe", "text"}}), SHOWN});
		test.check("a counted name may hold a space", !run.isError && run.says("spaced words"), run.text);
		run = pipeInBase({python("print('one.txt')"), step("tally", {{"pipe", "text"}, {"filter", "no such row"}}), SHOWN});
		test.check("a filter that kept nothing still hands on nothing",
			run.isError && run.says("the previous step named no file that exists"), run.text);
	}

	void quotedNames(testCase& test) {
		const Json listing = step("git", {{"args", Json::list({"ls-files"})}});
		const Json status = step("git", {{"args", Json::list({"status", "--short"})}});
		std::string repository = repositoryWith(test, "süß/größe \"1\".txt");
		reply run = mcpSuite::callPipe(Json::list({with(listing, "filter", "txt"), SHOWN}), repository);
		test.check("a name that git quotes is read", showsOne(run), run.text);
		run = mcpSuite::callPipe(Json::list({with(status, "filter", "txt"), SHOWN}), repository);
		test.check("so is one after its state", showsOne(run), run.text);
		run = mcpSuite::callPipe(Json::list({python(R"(print('"s\\303\\274\\303\\237"'))"),
			step("ls", {{"pipe", "files"}})}), repository);
		test.check("and that of a folder", !run.isError && run.says("— 1 path in") && run.says("größe"), run.text);
		run = mcpSuite::callPipe(Json::list({python(R"re(print(r'"s\303\274\303\237/gr\303\266\303\237e \"1\".txt":1:first'))re"),
			SHOWN}), repository);
		test.check("and one before a line number", showsOne(run), run.text);
	}

	void linesWithoutAFile(testCase& test) {
		writeTwo(test);
		reply run = pipeInBase({python("print('one.txt\\n\\nsrc/missing.h')"), SHOWN});
		test.check("a line that names no file is told of", showsOne(run)
			&& run.says("\nnote: steps[1] (show): 1 of 2 lines named no existing file: src/missing.h"), run.text);
		run = pipeInBase({python("print('one.txt')\nfor n in range(9): print('gone', n)\nprint('gone 8')"), SHOWN});
		test.check("of many a few are named, each once",
			run.says("10 of 11 lines named no existing file: gone 0, gone 1, gone 2 and 6 more"), run.text);
		run = pipeInBase({python("print('one.txt\\n' + 'x' * 5000)"), SHOWN});
		test.check("a long one is cut", run.says("1 of 2 lines named no existing file: xxx") && run.text.size() < 1000, run.text);
		run = pipeInBase({python("print('one.txt\\ntwo.txt\\none.txt')"), SHOWN});
		test.check("nothing is said when every line names one",
			!run.isError && run.says("— 2 files in") && !run.says("no existing"), run.text);
		run = pipeInBase({python("print('one.txt\\ngone.txt')"), step("grep", {{"pipe", "files"}, {"pattern", "absent"}})});
		test.check("a step that found nothing tells of it too", run.says("1 of 2 lines named no existing file: gone.txt"),
			run.text);
	}

	std::string classes() {
		std::string text;
		for(int number = 1; number <= 30; number++) {
			const std::string name = "Store" + std::to_string(number);
			text += "class " + name + ":\n\tsize = " + std::to_string(number * 3) + "\n\tlimit = \"strict\"\n"
				"\tdef load(self):\n\t\treturn " + name + ".rows\n\n";
		}
		return text;
	}

	void filterOverFolded(testCase& test) {
		test.write("stores.py", classes());
		test.write("one.txt", "first words\n");
		const Json stores = step("show", {{"file", "stores.py"}});
		reply run = pipeInBase({stores});
		test.check("a pipe folds blocks that are alike", run.says("blocks are alike"), run.text);
		const Json filter = "return Store1[78]\\.";
		const Json one = step("show", {{"file", "one.txt"}});
		for(const Json& steps : {Json::list({stores}), Json::list({one, stores, one})}) {
			run = callInBase("ft_pipe", {{"steps", steps}, {"filter", filter}});
			test.check("a filter on the pipe reads the lines as they were", run.says("\treturn Store17.rows\n")
				&& run.says("\treturn Store18.rows\n") && run.says("\nfilter kept 2 of "), run.text);
		}
		run = callInBase("ft_pipe", {{"steps", Json::list({stores})}, {"filter", "^# show"}});
		test.check("and the labels with them", run.says("\n# show stores.py\n"), run.text);
	}

	const testGroup GROUP("mcp", {{"files named on stderr", errorsOfPrograms},
		{"files named by a program in another folder", foldersOfPrograms}, {"files named from the top", namesFromTheTop},
		{"files named in data", dataWithoutAList}, {"files in git's quotes", quotedNames},
		{"lines that name no file", linesWithoutAFile}, {"a filter over folded blocks", filterOverFolded}});
}
