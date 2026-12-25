// The examples in README.md and docs: what a document says a command or a tool answers is what it answers.
//
// A block marked console holds command lines, each after "$ ", with what it prints below it. A block marked mcp holds
// one call, a tool's name and its arguments as JSON, then a blank line and the answer. "..." stands for any text. The
// examples of a document follow one another in the same home, /home/you, and in a copy of tests/fixtures/shop, /work/shop.
#include "files.h"
#include "mcpClient.h"
#include "process.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	const std::string FENCE = "```";
	const std::string PROMPT = "$ ";

	struct block {
		// What stands after the fence that opens it.
		std::string mark;
		Strings lines;
	};

	struct example {
		// A command line, or a tool with its arguments.
		std::string asked;
		std::string answer;
	};

	std::string sourceFolder() {
		return files::folderOf(files::folderOf(process::ownPath()));
	}

	std::vector<block> blocksOf(const std::string& document) {
		std::vector<block> blocks;
		bool isInside = false;
		for(const std::string& line : text::split("\n", document)) {
			if(text::startsWith(line, FENCE)) {
				isInside = !isInside;
				if(isInside) blocks.push_back({line.substr(FENCE.size()), {}});
			} else if(isInside) {
				blocks.back().lines.push_back(line);
			}
		}
		return blocks;
	}

	std::vector<example> commandsIn(const Strings& lines) {
		std::vector<example> commands;
		for(const std::string& line : lines) {
			if(text::startsWith(line, PROMPT)) {
				commands.push_back({line.substr(PROMPT.size()), ""});
			} else if(!commands.empty()) {
				commands.back().answer += line + "\n";
			}
		}
		return commands;
	}

	example callIn(const Strings& lines) {
		const std::string whole = text::join("\n", lines);
		const std::size_t blank = whole.find("\n\n");
		if(blank == text::npos) return {whole, ""};
		return {whole.substr(0, blank), whole.substr(blank + 2)};
	}

	// The home and the project the documents speak of, and what a program answers in them.
	class documentedPlaces {
	public:
		explicit documentedPlaces(testCase& test) : test(test), home(test.pathOf("you")), shop(test.pathOf("shop")) {
			for(const char* name : {"src/cart.py", "src/invoice.py", "access.log"}) copyOfShop(name);
			test.makeFolder("you/.local/bin");
			for(const char* name : {"ft", "ft-full", "ft-mcp", "ft-hook", "leanft", "codeloop"}) install(name);
			test.write("you/.claude.json", R"({"mcpServers":{"ftmcp":{"type":"stdio","command":"ft-mcp"}}})");
			testEnvironment::set("HOME", home);
			testEnvironment::set("PATH", home + "/.local/bin:" + process::environmentValue("PATH"));
			for(const char* moved : {"XDG_CONFIG_HOME", "CLAUDE_CONFIG_DIR"}) testEnvironment::unset(moved);
		}

		std::string answerTo(const std::string& command) const {
			return documented(programAnswer::ofShell(placed(command), {.folder = shop}).all());
		}

		std::string answerToCall(const std::string& call) const {
			const std::size_t space = call.find(' ');
			if(space == text::npos) return "no arguments: " + call;
			const Json::Parsed arguments = Json::parse(placed(call.substr(space + 1)));
			if(!arguments.isValid()) return "no JSON: " + call;
			return documented(mcpClient::callAlone(call.substr(0, space), arguments.value, {.folder = shop}).text);
		}

	private:
		testCase& test;
		std::string home;
		std::string shop;

		void copyOfShop(const std::string& name) {
			const std::optional<std::string> content = files::read(sourceFolder() + "/tests/fixtures/shop/" + name);
			if(!content) test.stop("the project of the examples is not there: " + files::lastProblem());
			test.write("shop/" + name, *content);
		}

		void install(const std::string& name) const {
			const std::string path = home + "/.local/bin/" + name;
			const bool isThere = files::copy(builtPrograms::path(name), path) && files::setMode(path, 0755);
			if(!isThere) test.stop("cannot copy " + name + ": " + files::lastProblem());
		}

		std::string placed(const std::string& words) const {
			return text::replace("/home/you", home, text::replace("/work/shop", shop, words));
		}

		std::string documented(const std::string& answer) const {
			return text::replace(home, "/home/you", text::replace(shop, "/work/shop", answer));
		}
	};

	void compare(testCase& test, const example& shown, const std::string& answer) {
		const std::string literal = regex::quoted(text::trimRight(shown.answer));
		const std::string expected = text::replace(regex::quoted("..."), ".*", literal);
		test.check("the answer to: " + shown.asked, regex::matches("~\\A" + expected + "\\z~s", text::trimRight(answer)),
			answer);
	}

	void checkExamples(testCase& test, const std::string& name) {
		const std::optional<std::string> document = files::read(sourceFolder() + "/" + name);
		if(!document) test.stop("cannot read " + name + ": " + files::lastProblem());
		const documentedPlaces places(test);
		for(const auto& [mark, lines] : blocksOf(*document)) {
			if(mark == "mcp") {
				const example call = callIn(lines);
				compare(test, call, places.answerToCall(call.asked));
			} else if(mark == "console") {
				for(const example& command : commandsIn(lines)) compare(test, command, places.answerTo(command.asked));
			}
		}
	}

	std::vector<listedTest> testsOfDocuments() {
		std::vector<listedTest> tests;
		for(const std::string name : {"README.md", "docs/CONFIG.md", "docs/LEANFT.md", "docs/HOOKS.md", "docs/SERVER.md"}) {
			tests.push_back({name, [name](testCase& test) { checkExamples(test, name); }});
		}
		return tests;
	}

	const testGroup GROUP("documents", testsOfDocuments());
}
