// Input that is read without much stack, yet took minutes or all of the memory: work repeated for every part of it.
#include "mcpClient.h"
#include "smallStack.h"
#include "testCase.h"

namespace {
	constexpr long long SECONDS = 10;

	programAnswer ft(const Strings& arguments) {
		return smallStack::ft(arguments, {.addressSpaceKilobytes = 4000000, .processorLimit = SECONDS});
	}

	void manyGlobstars(testCase& test) {
		test.write("t/a/b/c/d/e/f/deep.txt", "needle\n");
		test.write("t/a/x/a/y/twice.txt", "needle\n");
		test.write("t/top.txt", "needle\n");
		const programAnswer every = ft({"grep", "-l", "needle", "t/" + text::repeat("**/", 99) + "*.txt"});
		test.answers("99 folders named ** find a file far down", every, 0, "t/a/b/c/d/e/f/deep.txt");
		test.check("and one in the folder itself", every.says("t/top.txt"), every.all());
		const programAnswer between = ft({"grep", "-l", "needle", "t/**/a/**/*.txt"});
		test.answers("a name between two of them has to be there", between, 0, "t/a/x/a/y/twice.txt");
		test.check("so the file above it is left out", !between.says("\nt/top.txt"), between.all());
		test.check("a file below two folders of that name is found once",
			text::countOf(between.output, "twice.txt") == 1, between.all());
	}

	void manySeparators(testCase& test) {
		test.write("a.txt", "needle\n");
		test.write("b.png", "needle\n");
		test.write("c.md", "needle\n");
		mcpClient server(smallStack::command("ft-mcp"), {});
		const auto search = [&](const std::string& include) {
			return server.measured("ft_grep", Json::object({{"pattern", "needle"},
				{"files", Json::list({test.folder()})}, {"recursive", true}, {"files_only", true}, {"include", include}}));
		};
		const auto [many, seconds] = search(text::repeat(",", 300000) + "*.txt");
		test.check("a glob after 300,000 commas is read", many.says("\na.txt") && !many.says("\nb.png"),
			many.text.substr(0, 500));
		test.check("in little time", seconds < SECONDS, std::to_string(seconds) + " s");
		const mcpClient::reply listed = search("*.{png,jpg}, *.txt").first;
		test.check("a comma inside braces parts no globs",
			listed.says("\na.txt") && listed.says("\nb.png") && !listed.says("\nc.md"), listed.text);
	}

	void manyColumns(testCase& test) {
		constexpr int COLUMNS = 300000;
		std::string header = "c0";
		for(int column = 1; column < COLUMNS; column++) header += ",c" + std::to_string(column);
		test.write("wide.csv", header + "\n" + text::repeat("1,", COLUMNS - 1) + "1\n");
		test.answers("a table of 300,000 columns is described", ft({"table", "wide.csv"}), 0, "c0");
	}

	void growingResults(testCase& test) {
		const std::string formats = text::repeat("hex,", 40) + "hex";
		test.answers("a text that doubles 41 times is refused", ft({"decode", "--encode", "--as", formats, "abcd"}), 1,
			"grows to over 256MB");
		test.answers("one that doubles twice is not", ft({"decode", "--encode", "--as", "hex,hex", "a"}), 0, "3631");
		const std::string glob = text::repeat("{a,b}", 16) + text::repeat("x", 100000);
		test.answers("brace lists that repeat a long text are refused", ft({"ls", glob}), 1, "over 256MB of globs");
	}

	const testGroup GROUP("deepInput", {{"many globstars", manyGlobstars}, {"many separators", manySeparators},
		{"many columns", manyColumns, company::none}, {"results that keep doubling", growingResults}});
}
