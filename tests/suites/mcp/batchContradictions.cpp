// Calls of ft_batch that say two things at once, or something it cannot do as asked: it refuses them before it writes,
// rather than write to a file, or change a place, that was not meant.
#include "batchCalls.h"

namespace {
	using batchCalls::batchIn;
	using batchCalls::replacing;
	using reply = mcpClient::reply;

	const std::string CONTENT = "one\ntwo\n";
	const Json FIRST_LINE = Json::list({replacing("one", "ONE")});

	Json only(const std::string& name, const Json& value) {
		return Json::object({{name, value}});
	}

	Json firstLineWith(const Json& fields) {
		return Json::list({replacing("one", "ONE").with(fields)});
	}

	// The string of a file whose list goes on with other parameters.
	std::string runTogether(const std::string& rest) {
		return FIRST_LINE.plain() + ", " + rest;
	}

	// Two files of one name, in the test's folder and in src/ under it.
	void writeBoth(testCase& test) {
		test.write("a.txt", CONTENT);
		test.write("src/a.txt", CONTENT);
	}

	bool areUntouched(testCase& test, const Strings& names) {
		for(const std::string& name : names) {
			if(test.read(name) != CONTENT) return false;
		}
		return true;
	}

	void underFolders(testCase& test) {
		writeBoth(test);
		test.write("lib/a.txt", CONTENT);
		const Json held = only("a.txt", FIRST_LINE);
		const std::vector<Json> calls = {only("src", held), only("src/", held), only(test.pathOf("src"), held),
			only("src", held.plain()), only("missing/folder", held), Json::object({{"src", held}, {"lib", held}})};
		for(const Json& given : calls) {
			const reply run = batchIn(test.folder(), given);
			test.check("files under the name of a folder are not taken from the base", run.isError
				&& run.says("names a folder") && areUntouched(test, {"a.txt", "src/a.txt", "lib/a.txt"}), run.text);
		}
		reply run = batchIn(test.folder(), only("src/a.txt", only("ops", FIRST_LINE)));
		test.check("a map under a file is refused as that", run.isError
			&& run.says("\"src/a.txt\" is a file, and takes an array of operations"), run.text);
		run = batchIn(test.folder(), only("src", only(test.pathOf("src/a.txt"), FIRST_LINE)));
		test.check("whole paths are taken from under a folder too",
			!run.isError && test.read("src/a.txt") == "ONE\ntwo\n" && test.read("a.txt") == CONTENT, run.text);
		run = batchIn(test.folder(), only("changes", held));
		test.check("and any path from under an invented key, which is said", !run.isError
			&& test.read("a.txt") == "ONE\ntwo\n" && run.says("note: the map under \"changes\" was read as the files"),
			run.text);
	}

	void strangeSwitches(testCase& test) {
		test.write("a.txt", CONTENT);
		const std::vector<std::pair<std::string, Json>> strays = {{"dry_run", true}, {"dryRun", "true"},
			{"preview", true}, {"apply", false}};
		for(const auto& [name, value] : strays) {
			const reply run = batchIn(test.folder(), Json::object({{name, value}, {"a.txt", FIRST_LINE}}));
			test.check("a switch it does not have stops the call", run.isError && areUntouched(test, {"a.txt"})
				&& run.says("\"" + name + "\" is no parameter of ft_batch, so nothing was written; its switches are "),
				run.text);
		}
		for(const std::string name : {"dry", "allow_invalid"}) {
			const reply run = batchIn(test.folder(), only("a.txt", firstLineWith(only(name, true))));
			test.check("so does one of the call's inside an edit", run.isError && areUntouched(test, {"a.txt"})
				&& run.says("a.txt edit #1: " + name + " is a switch of the whole call"), run.text);
		}
		for(const Json& off : {Json(false), Json("false")}) {
			test.write("off.txt", CONTENT);
			const reply made = batchIn(test.folder(), only("off.txt", firstLineWith(only("dry", off))));
			test.check("but one that is off asks for nothing", !made.isError && test.read("off.txt") == "ONE\ntwo\n",
				made.text);
		}
		const reply run = batchIn(test.folder(), only("a.txt", firstLineWith(only("dry_run", true))));
		test.check("and one that an edit does not have", run.isError && areUntouched(test, {"a.txt"})
			&& run.says("a.txt edit #1: there is no 'dry_run'"), run.text);
		for(const auto& [name, value] : std::vector<std::pair<std::string, Json>>{{"dry_run", 1}, {"dryRun", "yes"}}) {
			const reply written = batchIn(test.folder(), only("a.txt", firstLineWith(only(name, value))));
			test.check("however " + name + " is turned on", written.isError && areUntouched(test, {"a.txt"})
				&& written.says("there is no '" + name + "'"), written.text);
		}
		const reply numbered = batchIn(test.folder(), only("a.txt", firstLineWith(Json::object({{"id", 1},
			{"dry_run", 0}}))));
		test.check("a number of the edit and a switch that is off stop nothing", !numbered.isError
			&& test.read("a.txt") == "ONE\ntwo\n", numbered.text);
	}

	void misspelledDry(testCase& test) {
		test.write("a.txt", CONTENT);
		test.write("b.txt", CONTENT);
		const std::vector<Json> values = {1, 0, 1.5, "yes", "", "[true]", false, nullptr, Json::list(), Json::list({true}),
			Json::object(), only("b.txt", FIRST_LINE), only("b.txt", FIRST_LINE).plain()};
		for(const Json& value : values) {
			const reply run = batchIn(test.folder(), Json::object({{"a.txt", FIRST_LINE}, {"dry_run", value}}));
			test.check("dry_run beside the files stops the call with " + value.plain(), run.isError
				&& run.says("\"dry_run\" is no parameter of ft_batch, so nothing was written")
				&& areUntouched(test, {"a.txt", "b.txt"}), run.text);
		}
		for(const std::string name : {"dryRun", "DRY", "dry-run", "--dry", "is_dry_run", "isDryRun", "dry run", "preview"}) {
			const reply run = batchIn(test.folder(), Json::object({{"a.txt", FIRST_LINE}, {name, 1}}));
			test.check("so does " + name, run.isError && areUntouched(test, {"a.txt"}), run.text);
		}
		const reply inside = batchIn(test.folder(), only("a.txt", runTogether("\"dry_run\": 1")));
		test.check("and one inside the string of a file", inside.isError && areUntouched(test, {"a.txt"}), inside.text);
		test.write("dry_run", CONTENT);
		const reply named = batchIn(test.folder(), only("dry_run", FIRST_LINE));
		test.check("a file of that name is edited all the same",
			!named.isError && test.read("dry_run") == "ONE\ntwo\n", named.text);
	}

	void hintWithAll(testCase& test) {
		test.write("a.txt", "one\none\none\n");
		for(const bool isRegex : {false, true}) {
			const Json fields = Json::object({{"hint", 2}, {"all", true}, {"regex", isRegex}});
			const reply run = batchIn(test.folder(), only("a.txt", firstLineWith(fields)));
			test.check("hint and all=true contradict each other", run.isError && test.read("a.txt") == "one\none\none\n"
				&& run.says("a.txt edit #1: all=true takes every match and hint pins one"), run.text);
		}
		const Json fields = Json::object({{"hint", 2}, {"all", "false"}});
		const reply run = batchIn(test.folder(), only("a.txt", firstLineWith(fields)));
		test.check("all=false goes with a hint", !run.isError && test.read("a.txt") == "one\nONE\none\n", run.text);
	}

	void controlsRunTogether(testCase& test) {
		writeBoth(test);
		const std::string otherBase = runTogether("\"base\": " + Json(test.pathOf("src")).plain());
		const reply based = batchIn(test.folder(), only("a.txt", otherBase));
		const reply unbased = mcpSuite::callTool("ft_batch", only("a.txt", otherBase), test.folder());
		for(const reply& run : {based, unbased}) {
			test.check("another base inside the string of a file is not passed over", run.isError
				&& run.says("\"base\" inside \"a.txt\" differs from the one the call runs with")
				&& areUntouched(test, {"a.txt", "src/a.txt"}), run.text);
		}
		reply run = batchIn(test.folder(), only("a.txt", runTogether("\"dry\": true")));
		test.check("a switch there counts", !run.isError && run.says("\"would_write\"")
			&& areUntouched(test, {"a.txt"}), run.text);
		run = batchIn(test.folder(), only("a.txt", runTogether("\"base\": " + Json(test.folder()).plain())));
		test.check("and the same base again is no contradiction",
			!run.isError && test.read("a.txt") == "ONE\ntwo\n", run.text);
	}

	void otherFileInEdit(testCase& test) {
		test.write("a.txt", CONTENT);
		test.write("b.txt", CONTENT);
		reply run = batchIn(test.folder(), only("a.txt", firstLineWith(only("file", "b.txt"))));
		test.check("an edit that names another file than it stands under is refused", run.isError
			&& run.says("an edit under \"a.txt\" names the file \"b.txt\"")
			&& areUntouched(test, {"a.txt", "b.txt"}), run.text);
		for(const std::string& same : {test.pathOf("a.txt"), std::string("./a.txt")}) {
			test.write("a.txt", CONTENT);
			run = batchIn(test.folder(), only("a.txt", firstLineWith(only("file", same))));
			test.check("one that names the same file is made",
				!run.isError && test.read("a.txt") == "ONE\ntwo\n", run.text);
		}
	}

	void namesItCannotHold(testCase& test) {
		test.write("t.txt", CONTENT);
		for(const std::string name : {"t.txt ", "t.txt\t", "t.txt\nx"}) {
			test.write(name, CONTENT);
			const reply run = batchIn(test.folder(),
				Json::object({{"t.txt", Json::list({replacing("two", "TWO")})}, {name, FIRST_LINE}}));
			test.check("a name that ends in a blank or holds a line break is refused for that", run.isError
				&& run.says("holds a line break or ends in a blank") && areUntouched(test, {"t.txt", name}), run.text);
		}
	}

	const testGroup GROUP("mcp", {{"a batch under the name of a folder", underFolders},
		{"switches a batch does not have", strangeSwitches},
		{"a dry switch written otherwise", misspelledDry}, {"hint with all", hintWithAll},
		{"base and switches run together with a file", controlsRunTogether},
		{"an edit that names another file", otherFileInEdit}, {"file names a batch cannot hold", namesItCannotHold}});
}
