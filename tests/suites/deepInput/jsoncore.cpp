// JSON, paths and patterns of any depth, in a program that has 512 KB of stack.
#include "files.h"
#include "jsonDocument.h"
#include "mcpClient.h"
#include "smallStack.h"
#include "testCase.h"

#include <sys/resource.h>

namespace {
	using smallStack::nested;

	constexpr long long LEVELS = 200000;

	// For what the test calls itself. The system holds a running program to the limit as well.
	void takeSmallStack(testCase& test) {
		constexpr rlim_t BYTES = smallStack::KILOBYTES * 1024;
		const rlimit stack = {BYTES, BYTES};
		const rlimit noCore = {0, 0};
		const bool isTaken = ::setrlimit(RLIMIT_STACK, &stack) == 0 && ::setrlimit(RLIMIT_CORE, &noCore) == 0;
		if(!isTaken) test.stop("no small stack");
	}

	Json nestedValue(testCase& test, const std::string& json) {
		const Json::Parsed parsed = Json::parse(json, 2 * LEVELS + 1);
		if(!parsed.isValid()) test.stop(parsed.problem);
		return parsed.value;
	}

	void valuesOfAnyDepth(testCase& test) {
		takeSmallStack(test);
		const std::string json = nested(R"({"a":1,"b":[2,)", "3", "]}", LEVELS);
		Json value = nestedValue(test, json);
		test.check("a deep value is written as it was read", value.plain() == json);
		test.check("it equals another of the same text", value == nestedValue(test, json));
		test.check("and none that differs in its innermost value",
			!(value == nestedValue(test, nested(R"({"a":1,"b":[2,)", "4", "]}", LEVELS))));
		const Json shared = value["b"];
		value = Json();
		const std::string beforePart = R"({"a":1,"b":)";
		test.check("a part of it outlives the whole", beforePart + shared.plain() + "}" == json);
	}

	void valueBuiltFromInside(testCase& test) {
		takeSmallStack(test);
		Json value = 1;
		for(long long level = 0; level < LEVELS; level++) {
			Json around = Json::object();
			around["in"] = std::move(value);
			value = std::move(around);
		}
		test.check("a value wrapped again and again is written",
			value.plain() == nested(R"({"in":)", "1", "}", LEVELS));
	}

	void levelsAllowed(testCase& test) {
		const std::string most = nested("[", "", "]", 512);
		test.same("512 levels are read", Json::parse(most).problem, "");
		test.same("one more is too deep", Json::parse("[" + most + "]").problem, Json::TOO_DEEP);
		test.same("an empty list counts as a level", Json::parse("[[]]", 1).problem, Json::TOO_DEEP);
		const jsonDocument deep = jsonDocument::parse(nested("[", "", "]", LEVELS));
		test.check("a document has any depth", deep.problem().empty() && deep.root().isList(), deep.problem());
	}

	void keysGivenTwice(testCase& test) {
		takeSmallStack(test);
		const jsonDocument mixed = jsonDocument::parse(
			R"({"a":{"x":[1]},"b":[{"c":1.0,"c":-0.0,"d":"\u0000\"é"}, {}, []],)"
			R"("a":{"y":12345678901234567890,"y":1e999,"z":[[],{"e":null,"e":true}]},"f":"end"})");
		test.same("the last value of a key stands where the key first stood", mixed.root().copy().plain(),
			R"({"a":{"y":1e999,"z":[[],{"e":true}]},"b":[{"c":-0,"d":"\u0000\"é"},{},[]],"f":"end"})");
		test.same("and what comes after it is found", std::string(mixed.root().find("f").text()), "end");
		test.check("the document says that it dropped one", mixed.hadRepeatedKey());

		const jsonDocument inside = jsonDocument::parse(nested("[", R"({"a":1,"b":2,"a":3})", "]", LEVELS));
		test.check("a key given twice far inside",
			inside.root().copy().plain() == nested("[", R"({"a":3,"b":2})", "]", LEVELS));
		const jsonDocument each = jsonDocument::parse(nested(R"({"a":[0],"a":)", "1", "}", LEVELS));
		test.check("and one at each level", each.root().copy().plain() == nested(R"({"a":)", "1", "}", LEVELS));
	}

	void jsonCommandOnSmallStack(testCase& test) {
		const std::string json = nested(R"({"a":)", "1", "}", LEVELS);
		test.answers("ft json prints a value of 200,000 levels",
			smallStack::ft({"json", "--stdin", "--path", "a"}, {.input = json}), 0, "a: object, 1 key");
		const std::string repeating = nested("[", R"({"a":1,"a":2})", "]", LEVELS);
		test.answers("and the shape of one with a key given twice",
			smallStack::ft({"json", "--stdin"}, {.input = repeating}), 0, "array of 1 array");
	}

	void deepMessage(testCase& test) {
		mcpClient client(smallStack::command("ft-mcp"), {});
		const std::string deep = nested("[", "", "]", LEVELS);
		const Json refused = client.exchange(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"ft_ls",)"
			R"("arguments":{"paths":)" + deep + "}}}");
		test.check("a message of 200,000 levels is refused", refused.has("error"), refused.plain());
		test.write("file.txt", "x");
		const mcpClient::reply next = client.call("ft_ls", Json::object({{"paths", Json::list({"file.txt"})}}));
		test.check("the server answers the next", !next.isError && next.says("file.txt"), next.text);
		const std::string folders = text::repeat("*/", 500000);
		const mcpClient::reply pattern = client.call("ft_ls", Json::object({{"paths", Json::list({folders})}}));
		test.check("a pattern of 500,000 folders is refused",
			pattern.isError && pattern.says("folders from its first wildcard"), text::part(pattern.text, -300));
	}

	void deepPatterns(testCase& test) {
		test.write(text::repeat("d/", 150) + "file.txt", "x");
		test.answers("a pattern through 150 folders finds its file",
			smallStack::ft({"ls", text::repeat("*/", 150) + "*.txt"}), 0, "file.txt");
		test.answers("one through 60,000 is refused in words",
			smallStack::ft({"ls", text::repeat("*/", 60000) + "x"}), 1,
			"a pattern may have 200 folders from its first wildcard on, and this one has 60000");
	}

	void foldersInFolders(testCase& test) {
		takeSmallStack(test);
		const std::string path = test.pathOf("made") + text::repeat("/a", 1500);
		test.check("a folder 1,500 levels down is made with its parents", files::makeFolder(path, 0777, true)
			&& files::isFolder(path), files::lastProblem());
		test.check("one that is there is no failure", files::makeFolder(path, 0777, true));
		test.check("but is when no parents are asked for", !files::makeFolder(path));
		test.check("a path through a folder still to be made",
			files::makeFolder(test.pathOf("new/../other/./x"), 0777, true)
			&& files::isFolder(test.pathOf("new")) && files::isFolder(test.pathOf("other/x")), files::lastProblem());
		test.write("file", "x");
		const bool isMadeInFile = files::makeFolder(test.pathOf("file/a/b"), 0777, true);
		test.check("none is made in a file", !isMadeInFile && files::lastProblem() == "Not a directory",
			files::lastProblem());
		const std::string longPath = test.pathOf("long/") + text::repeat("a/", 500000);
		const bool isMade = files::makeFolder(longPath, 0777, true);
		test.check("a path of 500,000 folders is refused", !isMade && files::lastProblem() == "File name too long",
			files::lastProblem());
		test.check("and leaves none behind", !files::exists(test.pathOf("long")));
	}

	void manyCommonRuns(testCase& test) {
		takeSmallStack(test);
		test.same("each common run counts, before and after the longest",
			text::similarPercent(text::repeat("a-", 150) + "middle" + text::repeat("b-", 150),
				text::repeat("a+", 150) + "middle" + text::repeat("b+", 150)), 306.0 * 2 * 100 / 1212);
		test.same("none is none", text::similarPercent("abc", "xyz"), 0.0);
		test.same("nor with an empty text", text::similarPercent("abc", ""), 0.0);
	}

	const testGroup GROUP("deepInput", {{"values of any depth", valuesOfAnyDepth},
		{"a value built from inside", valueBuiltFromInside}, {"levels allowed", levelsAllowed},
		{"keys given twice", keysGivenTwice}, {"ft json on a small stack", jsonCommandOnSmallStack},
		{"a deep message", deepMessage}, {"deep patterns", deepPatterns}, {"folders in folders", foldersInFolders},
		{"many common runs", manyCommonRuns}});
}
