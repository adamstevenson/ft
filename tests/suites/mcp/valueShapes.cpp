// Values in another shape than a schema wants: one value for a list, a list for one value, and copied quotes.
#include "files.h"
#include "mcpCalls.h"
#include "regex.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::firstLineOf;
	using mcpCalls::hasStatistic;

	// How the server read the first of three values of a parameter, the calls alike but for it: the third such call is
	// answered with the place the calls differ in and its values, and a list of one names its item there: args[0].
	Json valueAsRead(testCase& test, const std::string& tool, const std::string& parameter, const Json& others,
			const std::vector<Json>& values) {
		const std::string folder = test.newFolder();
		for(const std::string file : {"a", "b", "c"}) test.write(folder + "/" + file, "");
		test.makeFolder(folder + "/moved");
		mcpClient server(mcpSuite::serverOptions(folder));
		Strings notes;
		for(const Json& value : values) {
			notes = server.notesOf(tool, others.with(Json::object({{parameter, value}})), "differ only in");
		}
		const std::optional<regex::match> found = regex::first(
			"~differ only in " + parameter + "(\\[0\\])?;.* items=(\\[.*\\]) base=~", text::join("", notes));
		if(!found) return notes;
		const Json items = Json::parse((*found)[2]).value;
		if(items.size() == 0) return notes;
		if((*found)[1].empty()) return items.at(0);
		return Json::list({items.at(0)});
	}

	void oneValueForAList(testCase& test) {
		const Json which = Json::object({{"command", "which"}});
		test.same("a string for a list of strings becomes a one-item list",
			valueAsRead(test, "ft_exec", "args", which, {"one", "two", "three"}), Json::list({"one"}));
		const Json readList = valueAsRead(test, "ft_show", "reads", Json::object(),
			{R"([{"file": "a"}])", R"([{"file": "b"}])", R"([{"file": "c"}])"});
		const Json readEither = valueAsRead(test, "ft_mv", "from", Json::object({{"to", "moved"}}), {"a", "b", "c"});
		test.same("a string for a list of objects or a string-or-list is left for its tool",
			Json::list({readList, readEither}), Json::list({R"([{"file": "a"}])", "a"}));
		test.same("a number for a list becomes a one-item list",
			valueAsRead(test, "ft_exec", "args", which, {7, 8, 9}), Json::list({7}));
		test.write("one.txt", "the one file\n");
		const mcpClient::reply run = basedTools(test).call("ft_show", {{"files", "one.txt"}});
		test.check("ft_show reads files given as one string", !run.isError && run.says("the one file"), run.text);
	}

	// With quoted commas, and values that only start like the ones asked for.
	void writeOrders(testCase& test) {
		test.write("orders.csv", "id,status,region,amount_cents,note\n1,refunded,EU,1000,\"late, damaged\"\n"
			"2,refunded_partial,EU,700,\"half, kept\"\n3,refunded,EU-UK,900,\"uk, rules\"\n4,refunded,EU,50,\"a, b\"\n");
	}

	const std::string REFUNDED_SUM = "sum of amount_cents over 2 rows (where status=refunded, region=EU): 1050";

	void conditionsOfATable(testCase& test) {
		writeOrders(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_table",
			{{"file", "orders.csv"}, {"where", "status=refunded,region=EU"}, {"sum", "amount_cents"}});
		test.check("ft_table sums the rows a comma-joined where string keeps",
			!run.isError && text::startsWith(run.text, REFUNDED_SUM), run.text);
		run = tools.call("ft_table", {{"file", "orders.csv"}, {"where", Json::list({"status=refunded", "region=EU"})},
			{"sum", "amount_cents"}});
		test.check("ft_table sum takes where as a list",
			!run.isError && run.says("over 2 rows (where status=refunded, region=EU): 1050"), run.text);
		run = tools.call("ft_table",
			{{"file", "orders.csv"}, {"where", "status==refunded && region==EU"}, {"sum", "amount_cents"}});
		test.check("ft_table reads where written with == and &&", !run.isError && text::startsWith(run.text,
			"sum of amount_cents over 2 rows (where status==refunded, region==EU): 1050"), run.text);
	}

	void statsOfATable(testCase& test) {
		writeOrders(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_stats", {{"files", Json::list({"orders.csv"})}, {"field", "amount_cents"},
			{"where", "status=refunded,region=EU"}, {"stats", "sum"}});
		Json suggested = Json::object();
		const std::optional<regex::match> call = regex::first("~ft_table (\\{.*\\})~", run.text);
		if(call) suggested = Json::parse((*call)[1]).value;
		test.check("ft_stats answers a CSV column as field and names the ft_table call for it", !run.isError
			&& hasStatistic(run.text, "sum", 1050) && suggested == Json::object({{"file", "orders.csv"},
				{"where", Json::list({"status=refunded,region=EU"})}, {"sum", "amount_cents"}}), run.text);
		run = tools.call("ft_table", suggested.fields());
		test.check("the ft_table call ft_stats suggests answers the question",
			!run.isError && text::startsWith(run.text, REFUNDED_SUM), run.text);
	}

	void listsForOneValue(testCase& test) {
		writeOrders(test);
		test.write("one.txt", "the one file\n");
		const basedTools tools(test);
		const Json orders = Json::list({"orders.csv"});
		mcpClient::reply run = tools.call("ft_table",
			{{"files", orders}, {"by", Json::list({"region", "status"})}, {"sum", Json::list({"amount_cents"})}});
		test.check("ft_table takes its file as a list of one, and by and sum as lists", !run.isError
			&& text::startsWith(run.text, "3 groups by region, status over 4 rows\n")
			&& regex::matches("~^EU +refunded +2 +1050$~m", run.text), run.text);
		run = tools.call("ft_table", {{"files", Json::list({"orders.csv", "one.txt"})}});
		test.check("but no list of two", run.isError && text::startsWith(run.text, "ft_table takes no files"), run.text);
		run = tools.call("ft_stats", {{"files", orders}, {"field", "amount_cents"}, {"stats", Json::list({"sum", "max"})}});
		test.check("ft_stats takes stats as a list",
			!run.isError && regex::matches("~^sum +2650\\nmax +1000$~m", run.text), run.text);
		run = tools.call("ft_tally", {{"files", orders}, {"field", "region"}, {"sort", true}});
		test.check("ft_tally reads sort=true as the order by count",
			!run.isError && regex::matches("~^ +3  EU$~m", run.text), run.text);
	}

	void brokenLinks(testCase& test) {
		test.makeFolder("links");
		test.makeLink("missing.txt", "links/dangling");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_link", {{"broken", true}, {"paths", Json::list({"links"})}});
		test.check("ft_link broken=true lists the broken links under the paths given", !run.isError
			&& text::startsWith(run.text, "1 broken link under links/") && run.says("links/dangling -> missing.txt"), run.text);
		run = tools.call("ft_link", {{"broken", "links"}});
		test.check("ft_link broken=\"folder\" still names the folder itself",
			!run.isError && text::startsWith(run.text, "1 broken link under links/"), run.text);
	}

	// A model copies an example's quoting (size="+128k") into the value; a size never holds a quote.
	void quotedValues(testCase& test) {
		test.write("big.bin", text::repeat("x", 135000));
		test.write("small.bin", "x");
		const Json paths = Json::list({test.folder()});
		const auto called = [&paths](const std::string& tool, const Json::Object& arguments) {
			return mcpSuite::callTool(tool, Json::object({{"paths", paths}}).with(arguments));
		};
		const mcpClient::reply plain = called("ft_find", {{"size", "+128k"}});
		const mcpClient::reply quoted = called("ft_find", {{"size", "\"+128k\""}});
		test.check("ft_find reads a quoted size as the bare one", !quoted.isError && firstLineOf(quoted) == firstLineOf(plain)
			&& quoted.says("big.bin") && !quoted.says("small.bin"), quoted.text);
		test.check("ft_find says how it read the quoted size",
			quoted.says("note: size was read as +128k, without the quotes around it")
			&& !plain.says("without the quotes"), quoted.text);
		mcpClient::reply run = called("ft_find", {{"size", "+128k\""}, {"limit", "'5'"}});
		test.check("a stray quote and a quoted number are read without them",
			!run.isError && run.says("big.bin") && run.says("note: limit was read as 5"), run.text);
		// An iname shaped like JSON is refused, and a piece that matched nothing is named, so neither answer reads as
		// complete.
		run = called("ft_hash", {{"iname", R"({"*": "*.jpg,*.png,*.mp4"}|)"}, {"size", "\"+4096\""}, {"compare", true}});
		test.check("ft_hash refuses an iname shaped like JSON, naming the form expected",
			run.isError && run.says("holds a quote") && run.says("iname=\"*.jpg,*.png\""), run.text);
		run = called("ft_hash", {{"iname", "*.BIN,*.png"}, {"size", "\"+4096\""}});
		test.check("ft_hash names the iname piece that matched nothing, and reads the quoted size once", !run.isError
			&& run.says("; iname *.png matched nothing") && text::countOf(run.text, "size was read as +4096") == 1, run.text);
	}

	// Read loosely, "false" would be true, "5m" 5 and "x" 0.
	void textForOtherTypes(testCase& test) {
		test.write("kept.txt", "one\ntwo\nthree\n");
		const basedTools tools(test);
		for(const Json& no : {Json("false"), Json("0"), Json(""), Json(0)}) {
			const mcpClient::reply run = tools.call("ft_write",
				{{"file", "kept.txt"}, {"content", "x\n"}, {"force", no}});
			test.check("force=" + no.plain() + " does not force", run.isError
				&& test.read("kept.txt") != "x\n", run.text);
		}
		mcpClient::reply run = tools.call("ft_write", {{"file", "kept.txt"}, {"content", "x\n"}, {"force", "no"}});
		test.check("a word that is neither true nor false is refused", run.isError
			&& run.text == "ft_write: force is true or false, not \"no\", so nothing ran", run.text);
		run = tools.call("ft_show", {{"file", "kept.txt"}, {"start", "2"}, {"end", " 2 "}});
		test.check("a number may come as text", !run.isError && run.says("lines 2-2 of 3"), run.text);
		run = tools.call("ft_exec",
			{{"command", "python3"}, {"args", Json::list({"-c", "print(1)"})}, {"timeout", "'9'"}});
		test.check("also with quotes around it, for a tool that is no ft command", run.says("timeout 9s")
			&& run.says("note: timeout was read as 9, without the quotes around it"), run.text);
		for(const auto& [name, value] : std::vector<std::pair<std::string, Json>>{{"timeout", "5m"}, {"timeout", true},
				{"timeout", Json::list({5})}}) {
			run = tools.call("ft_exec", {{"command", "python3"}, {"args", Json::list({"-V"})}, {name, value}});
			test.check(value.plain() + " is no number", run.isError
				&& run.text == "ft_exec: timeout is a number, not " + value.plain() + ", so nothing ran", run.text);
		}
		run = tools.call("ft_each", {{"step", mcpCalls::step("exec", {{"command", "python3"},
			{"args", Json::list({"-c", "import sys; sys.exit(int(sys.argv[1]))", "{item}"})}})},
			{"items", Json::list({"1", "0"})}, {"stop_on_failure", "false"}});
		test.check("stop_on_failure=\"false\" does not stop", text::startsWith(run.text, "2 items: "), run.text);
	}

	void switchesOfABatch(testCase& test) {
		test.write("twice.txt", "one\none\n");
		const basedTools tools(test);
		const auto edit = [](const Json& all) {
			return Json::list({Json::object({{"op", "replace"}, {"anchor", "one"}, {"with", "1"}, {"all", all}})});
		};
		mcpClient::reply run = tools.call("ft_batch", {{"twice.txt", edit("false")}});
		test.check("all=\"false\" does not take every place",
			run.isError && test.read("twice.txt") == "one\none\n", run.text);
		run = tools.call("ft_batch", {{"twice.txt", edit("each")}});
		test.check("a switch of an edit that is neither is refused",
			run.isError && run.says("twice.txt edit #1: all is true or false, not \"each\""), run.text);
		run = tools.call("ft_batch", {{"twice.txt", edit(true)}, {"dry", "maybe"}});
		test.check("and so is one of the call", run.isError
			&& run.says("dry is true or false, not \"maybe\", so nothing was written"), run.text);
		run = tools.call("ft_batch", {{"twice.txt", edit("true")}, {"dry", "false"}});
		test.check("dry=\"false\" writes", !run.isError && test.read("twice.txt") == "1\n1\n", run.text);
	}

	// A path wrapped in quotes or in a JSON list is refused, naming the path meant.
	void wrappedPaths(testCase& test) {
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_write", {{"file", "\"out.txt\""}, {"content", "x\n"}});
		test.check("a quoted path is refused before anything is written, naming the path meant", run.isError
			&& run.says("stray quotes") && run.says("pass \"out.txt\"")
			&& files::matching(test.pathOf("*out.txt*")).empty(), run.text);
		test.write("hello.php", "<?php echo 'hi';\n");
		run = tools.call("ft_show", {{"file", "[\"hello.php\"]"}});
		test.check("a JSON list in a path string is refused, naming the path meant",
			run.isError && run.says("pass \"hello.php\""), run.text);
	}

	const testGroup GROUP("mcp", {{"one value for a list", oneValueForAList},
		{"conditions of ft_table", conditionsOfATable}, {"ft_stats of a table", statsOfATable},
		{"a list for one value", listsForOneValue}, {"broken links", brokenLinks},
		{"values with copied quotes", quotedValues}, {"text for a number or a boolean", textForOtherTypes},
		{"switches of a batch as text", switchesOfABatch}, {"wrapped paths", wrappedPaths}});
}
