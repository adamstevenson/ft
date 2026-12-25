// ft_rm, ft_mkdir, ft_mv, ft_cp; du, df, stat, chmod, link, find and hash as steps of a pipe; ft_ps holding; and the
// shared output filter.
#include "files.h"
#include "hash.h"
#include "mcpCalls.h"
#include "regex.h"
#include "testEnvironment.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::hasStatistic;
	using mcpCalls::hasTally;
	using mcpCalls::step;
	using mcpCalls::tallyOf;
	using mcpSuite::callTool;
	using mcpSuite::lastStepText;

	void removals(testCase& test) {
		test.write("gone.txt", "x\n");
		const Json gone = Json::object({{"file", test.pathOf("gone.txt")}});
		mcpClient::reply run = callTool("ft_rm", gone);
		test.check("ft_rm deletes a file", !run.isError && !files::exists("gone.txt") && run.says("deleted"), run.text);
		run = callTool("ft_rm", gone);
		test.check("ft_rm errors on a missing file", run.isError && run.says("no such file"), run.text);
		test.write("sub/kept.txt", "x");
		run = callTool("ft_rm", Json::object({{"file", test.pathOf("sub")}}));
		test.check("ft_rm refuses a directory that holds a file",
			run.isError && files::isFolder("sub") && run.says("directory"), run.text);
	}

	void copiesAndMoves(testCase& test) {
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_mkdir", {{"paths", Json::list({"made/deep"})}});
		test.check("ft_mkdir creates folders against base and prints them relative to it", !run.isError
			&& files::isFolder("made/deep")
			&& text::trim(run.text) == "created made/deep (2 new folders); done, no need to check", run.text);
		test.write("one.txt", "1\n");
		test.write("two.txt", "2\n");
		run = tools.call("ft_mv", {{"from", "one.txt"}, {"to", "uno.txt"}});
		test.check("ft_mv takes a single from as a string", !run.isError && files::isFile("uno.txt")
			&& text::startsWith(run.text, "moved one.txt to uno.txt"), run.text);
		run = tools.call("ft_cp", {{"from", Json::list({"uno.txt", "two.txt"})}, {"to", "made"}});
		test.check("ft_cp takes a list of from paths into a folder", !run.isError && files::isFile("made/uno.txt")
			&& files::isFile("made/two.txt") && files::isFile("two.txt"), run.text);
		run = tools.call("ft_cp", {{"from", "two.txt"}, {"to", "made/two.txt"}});
		test.check("ft_cp refuses to overwrite as a tool error", run.isError && run.says("force"), run.text);
	}

	// 600 bytes in three files, two of them the same, and a dangling link.
	void writeTree(testCase& test) {
		test.write("tree/a.php", text::repeat("a", 100));
		test.write("tree/b.php", text::repeat("a", 100));
		test.write("tree/sub/c.php", text::repeat("c", 400));
		test.makeLink("missing.txt", "tree/dangling");
	}

	const Json TREE = Json::list({"tree"});
	const Json PHP_FILES = step("find", {{"paths", TREE}, {"name", "*.php"}});

	Json statsOf(const std::string& pattern, const std::string& stats) {
		return step("stats", {{"pipe", "text"}, {"pattern", pattern}, {"stats", stats}});
	}

	// Their data is read by stats and tally: raw values, no labels.
	void sizesHandedOn(testCase& test) {
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({PHP_FILES, statsOf("\\t(\\d+)$", "count,sum")});
		test.check("find hands path TAB bytes on, so stats sums the sizes",
			!run.isError && hasStatistic(run.text, "count", 3) && hasStatistic(run.text, "sum", 600), run.text);
		run = tools.pipe({step("du", {{"paths", TREE}}), statsOf("\\t(\\d+)\\t\\d+$", "sum")});
		// The dangling link is listed apart in a note, never counted as bytes.
		test.check("du hands its entries on, not its sentence, so stats sums the bytes",
			!run.isError && hasStatistic(run.text, "sum", 600), run.text);
		run = tools.pipe({step("df", {{"paths", TREE}}), statsOf("\\t(\\d+)$", "count")});
		test.check("df hands one record per mount on, the table header left out",
			!run.isError && hasStatistic(run.text, "count", 1), run.text);
	}

	void namesHandedOn(testCase& test) {
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("hash", {{"paths", TREE}}), tallyOf("^(\\w+)\\t")});
		test.check("hash hands hash TAB path on, so tally counts the identical files",
			!run.isError && hasTally(run.text, 2, hash::ofText(text::repeat("a", 100), "sha256")), run.text);
		run = tools.pipe({step("ls", {{"paths", TREE}}), tallyOf(" -> (\\S+)\\t")});
		test.check("ls hands a link on with its target, so tally reads where links point",
			!run.isError && hasTally(run.text, 1, "missing.txt") && run.says("1 value from 4 lines"), run.text);
		run = tools.pipe({step("stat", {{"paths", Json::list({"tree/a.php", "tree/sub"})}}), tallyOf("\\t(file|folder)\\t")});
		test.check("stat hands path, type, bytes, mode and time on as data",
			!run.isError && hasTally(run.text, 1, "file") && hasTally(run.text, 1, "folder"), run.text);
		run = tools.pipe({step("link", {{"broken", "tree"}}), step("grep", {{"pipe", "text"}, {"pattern", "missing"}})});
		test.check("link broken hands link TAB target on, not its sentence", !run.isError
			&& run.says("dangling\tmissing.txt") && !text::contains(lastStepText(run.text), "broken link under"), run.text);
	}

	void filesTaken(testCase& test) {
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("find", {{"paths", TREE}, {"name", "c.php"}}),
			step("stat", {{"pipe", "files"}})});
		test.check("stat reads the files a find names",
			!run.isError && run.says("c.php: a file of 400 bytes, 1 line"), run.text);
		run = tools.pipe({PHP_FILES, step("chmod", {{"pipe", "files"}, {"mode", "600"}})});
		const std::optional<struct stat> changed = files::status("tree/sub/c.php");
		test.check("chmod changes the files a find names", !run.isError && changed && (changed->st_mode & 0777) == 0600
			&& run.says("changed 3 of 3 paths"), run.text);
	}

	const std::string FIRST_LINES = "first lines of the result, to fit the pattern to:\n";

	// The first line and the matching lines stay, then a count of what it kept.
	void filteredCall(testCase& test) {
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_find", {{"paths", TREE}, {"filter", "c\\.php"}});
		test.check("filter keeps the matching rows under the first line and counts them", !run.isError
			&& text::startsWith(run.text, "3 regular files, 1 folder") && run.says("tree/sub/c.php") && !run.says("tree/a.php")
			&& regex::matches("~\\nfilter kept 1 of \\d+ lines$~", run.text), run.text);
		run = tools.call("ft_find", {{"paths", TREE}, {"filter", "no-such-row"}});
		test.check("filter that matches nothing keeps the summary line and shows the first lines it sifted", !run.isError
			&& text::startsWith(run.text, "3 regular files, 1 folder")
			&& regex::matches("~^[^\\n]*\\nfilter kept 0 of \\d+ lines; "
				"the first line counts the whole result, before the filter\\n" + FIRST_LINES
				+ "[^\\n]+\\n[^\\n]+$~", run.text), run.text);
		run = tools.call("ft_find", {{"paths", TREE}, {"filter", "("}});
		test.check("filter refuses a PCRE that does not compile before the tool runs", run.isError
			&& text::startsWith(run.text, "filter is not a PCRE that compiles") && run.says("nothing ran"), run.text);
	}

	void filteredStep(testCase& test) {
		writeTree(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.pipe({step("find", {{"paths", TREE}, {"filter", "no-such-row"}})});
		test.check("filter on a pipe step that keeps nothing shows the first lines it sifted",
			!run.isError && run.says(FIRST_LINES) && run.says("filter kept 0 of"), run.text);
		run = tools.pipe({PHP_FILES.with(Json::object({{"filter", "[ab]\\.php"}})), statsOf("\\t(\\d+)$", "count,sum")});
		test.check("filter on a pipe step narrows the data the next step reads", !run.isError
			&& hasStatistic(run.text, "count", 2) && hasStatistic(run.text, "sum", 200)
			&& run.says("filter kept 2 of 3 lines"), run.text);
		run = tools.pipe({step("find", {{"paths", TREE}, {"filter", "("}})});
		test.check("filter on a pipe step is refused before the pipe runs",
			run.isError && text::startsWith(run.text, "steps[0]: filter is not a PCRE"), run.text);
	}

	void heldFiles(testCase& test) {
		writeTree(test);
		const startedProgram holder({"/bin/sh", "-c", "exec sleep 60 3<tree/a.php"});
		const std::string commandLine = "/proc/" + holder.pidText() + "/cmdline";
		waitFor([&]() { return text::startsWith(test.read(commandLine), "sleep"); });
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_ps", {{"holding", Json::list({"tree/a.php"})}});
		test.check("ft_ps holding names the process that holds a file open", !run.isError
			&& text::startsWith(run.text, "1 process holds ") && run.says("a.php open, none writing"), run.text);
		run = tools.call("ft_ps", {{"holding", TREE}, {"recursive", true}});
		test.check("ft_ps holding recursive finds the open file under a folder",
			!run.isError && run.says("a.php open"), run.text);
		run = tools.call("ft_ps", {{"holding", Json::list({"tree/b.php"})}});
		test.check("ft_ps holding of a file nobody holds says so",
			!run.isError && text::startsWith(run.text, "nobody has "), run.text);
		run = tools.call("ft_ps", {{"deleted", true}, {"holding", TREE}});
		test.check("ft_ps deleted limited to holding paths finds none there",
			!run.isError && text::startsWith(run.text, "no deleted file in "), run.text);
	}

	const testGroup GROUP("mcp", {{"ft_rm", removals}, {"ft_mkdir, ft_mv and ft_cp", copiesAndMoves},
		{"sizes handed on", sizesHandedOn}, {"names handed on", namesHandedOn}, {"files taken from a find", filesTaken},
		{"a filter on a call", filteredCall}, {"a filter on a step", filteredStep}, {"ft_ps holding", heldFiles}});
}
