// ft_replace across files, and the editing tool that is gone.
#include "mcpSuite.h"

namespace {
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	Json replacement(const std::string& search, const std::string& with, const Json& files) {
		return Json::object({{"search", search}, {"replacement", with}, {"files", files}});
	}

	void replacements(testCase& test) {
		test.write("r1.txt", "old value here\n");
		test.write("r2.txt", "old value there\n");
		reply run = callTool("ft_replace",
			replacement("old value", "new value", Json::list({test.pathOf("r1.txt"), test.pathOf("r2.txt")})));
		test.check("ft_replace rewrites across files",
			!run.isError && test.read("r1.txt") == "new value here\n" && test.read("r2.txt") == "new value there\n", run.text);

		test.write("re.txt", "id=41\n");
		const Json numbered = Json::list({test.pathOf("re.txt")});
		run = callTool("ft_replace", replacement("id=(\\d+)", "id=[$1]", numbered).with(Json::object({{"regex", true}})));
		test.check("ft_replace regex mode keeps backrefs", !run.isError && test.read("re.txt") == "id=[41]\n", run.text);
		run = callTool("ft_replace", replacement("absent", "x", numbered).with(Json::object({{"expect", 1}})));
		test.check("ft_replace expect mismatch is an error", run.isError, run.text);

		const std::string dashed = "x \xE2\x80\x94 y \xC3\xA9";
		test.write("u8.txt", "alpha beta\n");
		run = callTool("ft_replace", replacement("beta", dashed, Json::list({test.pathOf("u8.txt")})));
		test.check("ft_replace keeps non-ASCII bytes through the shell (escapeshellarg needs a UTF-8 ctype)",
			!run.isError && test.read("u8.txt") == "alpha " + dashed + "\n", run.text + " | " + test.read("u8.txt"));

		test.write("fr.txt", "x\nx\nx\n");
		run = callTool("ft_replace",
			replacement("x", "y", Json::list({test.pathOf("fr.txt")})).with(Json::object({{"first", true}})));
		test.check("ft_replace first replaces only the first match",
			!run.isError && test.read("fr.txt") == "y\nx\nx\n", run.text);
	}

	void refusals(testCase& test) {
		test.write("conf.json", "{\"a\": 1}\n");
		const Json conf = Json::list({test.pathOf("conf.json")});
		reply run = callTool("ft_replace", replacement("1}", "1", conf));
		test.check("a result that would not parse is refused in the tool's own words", run.isError
			&& run.says("would not parse") && run.says("pass allow_invalid=true") && !run.says("--allow-invalid"), run.text);
		test.same("and the file stays", test.read("conf.json"), "{\"a\": 1}\n");

		run = callTool("ft_replace", replacement("a", "b", Json::list({test.pathOf("*.json")})));
		test.check("a glob is refused with what to do", run.isError && run.says("a glob is not expanded here"), run.text);
		run = callTool("ft_rm", Json::object({{"paths", Json::list({test.pathOf("*.json")})}}));
		test.check("so it is by ft_rm", run.isError && run.says("takes no glob: give the folder, with name "), run.text);
	}

	void removedTool(testCase& test) {
		test.write("re.txt", "id=[41]\n");
		const reply run = callTool("ft_setlines",
			Json::object({{"file", test.pathOf("re.txt")}, {"start", 1}, {"end", 1}, {"content", "x"}}));
		test.check("ft_setlines is no longer exposed", run.isError && run.says("unknown tool"), run.text);
	}

	const testGroup GROUP("mcp", {{"text replaced", replacements}, {"replacements refused", refusals},
		{"a tool that is gone", removedTool}});
}
