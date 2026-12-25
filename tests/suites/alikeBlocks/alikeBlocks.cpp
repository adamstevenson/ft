// Long answers of ft_show and ft_grep in which most blocks are alike: shown once, with nothing lost.
#include "hash.h"
#include "mcpClient.h"
#include "regex.h"
#include "testCase.h"

#include <map>

namespace {
	using numberedLines = std::map<long long, std::string>;

	const std::string FOLDED = "blocks are alike";

	// Thirty classes, the twelfth with a method more and the twentieth with another word where the others agree.
	std::string classes() {
		std::string text = "# The stores.\n";
		for(int number = 1; number <= 30; number++) {
			const std::string name = "Store" + std::to_string(number);
			std::string limit = "strict";
			if(number == 20) limit = "loose";
			text += "class " + name + ":\n\tsize = " + text::format("%.1f", number * 1.5) + "\n\tlimit = \"" + limit
				+ "\"\n\tdef load(self):\n\t\treturn " + name + ".rows\n";
			if(number == 12) text += "\tdef drop(self):\n\t\tpass\n";
			text += "\n";
		}
		return text;
	}

	// The lines of a text by their numbers.
	numberedLines numbered(const std::string& text) {
		numberedLines lines;
		for(const std::string& line : text::split("\n", text::part(text, 0, -1))) {
			lines[static_cast<long long>(lines.size()) + 1] = line;
		}
		return lines;
	}

	// The numbered lines that a folded answer stands for.
	numberedLines unfolded(const std::string& answer) {
		numberedLines lines;
		numberedLines pattern;
		for(const std::string& line : text::split("\n", answer)) {
			if(const auto shared = regex::first("~^\\+(\\d+):(.*)$~s", line)) {
				pattern[text::toInteger((*shared)[1])] = (*shared)[2];
			} else if(const auto whole = regex::first("~^(\\d+):(.*)$~s", line)) {
				lines[text::toInteger((*whole)[1])] = (*whole)[2];
			} else if(text::startsWith(line, "each by the number")) {
				for(const std::string& block : text::split("; ", text::split(": ", line, 2)[1])) {
					const Strings words = text::split(" ", block);
					for(const auto& [offset, text] : pattern) {
						lines[text::toInteger(words[0]) + offset] = regex::replaceEach("~‹(\\d+)›~", [&](const regex::match& marker) {
							return words[static_cast<std::size_t>(text::toInteger(marker[1]))];
						}, text);
					}
				}
				pattern.clear();
			}
		}
		return lines;
	}

	Json shown(const std::string& file) {
		return Json::object({{"tool", "show"}, {"file", file}});
	}

	std::string piped(mcpClient& server, const Json& steps) {
		return server.call("ft_pipe", Json::object({{"steps", steps}})).text;
	}

	void foldedRead(testCase& test) {
		test.write("stores.py", classes());
		mcpClient server;
		const std::string answer = piped(server, Json::list({shown("stores.py")}));
		test.check("blocks that are alike are given once", text::contains(answer, "28 of 30 " + FOLDED), answer);
		test.check("and every line can be told from the answer", unfolded(answer) == numbered(classes()), answer);
		test.check("the one with a line more is shown whole", text::contains(answer, "\tdef drop(self):"), answer);
		test.check("so is the one with another word", text::contains(answer, "\tlimit = \"loose\""), answer);
		test.check("the answer is less than half as long", answer.size() * 2 < classes().size(), answer);
		test.same("and says once how to get the lines", text::countOf(answer, "gives every line as it is"), 1);
	}

	void foldedSearch(testCase& test) {
		test.write("stores.py", classes());
		mcpClient server;
		Json search = Json::object({{"files", Json::list({"stores.py"})}, {"pattern", "class|size|def|return"},
			{"plain", true}, {"limit", 300}});
		const std::string answer = server.call("ft_grep", search).text;
		numberedLines matching = numbered(classes());
		std::erase_if(matching, [](const auto& line) { return !regex::matches("~class|size|def|return~", line.second); });
		test.check("a search folds too", text::contains(answer, FOLDED), answer);
		test.check("and keeps every match and its line", unfolded(answer) == matching, answer);
		search["plain"] = false;
		const mcpClient::reply tagged = server.call("ft_grep", search);
		test.check("one with tags for an edit does not", !tagged.says(FOLDED), tagged.text);
	}

	void leftAsTheyAre(testCase& test) {
		test.write("stores.py", classes());
		test.write("short.py", text::part(classes(), 14, 200));
		mcpClient server;
		const mcpClient::reply alone = server.call("ft_show", Json::object({{"file", "stores.py"}}));
		test.check("one file read by itself is shown as it is", !alone.says(FOLDED), alone.text);
		const Json files = Json::list({"stores.py", "short.py"});
		const mcpClient::reply both = server.call("ft_show", Json::object({{"files", files}}));
		test.check("several files are folded", both.says(FOLDED), both.text);
		test.check("a short one among them is not", both.says("1:class Store1:\n2:"), both.text);

		const Json counting = Json::object({{"tool", "grep"}, {"pipe", "text"}, {"pattern", "def load"}, {"count", true}});
		const std::string counted = piped(server, Json::list({shown("stores.py"), counting}));
		test.check("a step that reads the result gets every line", text::contains(counted, "30"), counted);

		test.write("marked.py", text::replace("\"strict\"", "\"‹1›\"", classes()));
		const std::string marked = piped(server, Json::list({shown("marked.py")}));
		test.check("lines that hold a marker are not folded", !text::contains(marked, FOLDED), marked);

		std::string prose;
		for(int number = 1; number <= 120; number++) {
			prose += text::repeat(hash::ofText("word " + std::to_string(number), "md5") + " ", number % 7 + 1) + ".\n";
		}
		test.write("prose.txt", prose);
		const std::string different = piped(server, Json::list({shown("prose.txt")}));
		test.check("nor are lines that have little in common", !text::contains(different, FOLDED), different);
	}

	const testGroup GROUP("alikeBlocks", {{"a read that folds", foldedRead}, {"a search that folds", foldedSearch},
		{"answers left as they are", leftAsTheyAre}});
}
