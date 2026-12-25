// ft_show of several files: one in UTF-16, one that cannot be read, rotations of a log, and settings files of one name,
// which are compared with each other.
#include "encoding.h"
#include "mcpCalls.h"
#include "testArchives.h"
#include "wallClock.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::sessionTexts;
	using mcpCalls::textAt;

	void writeStems(testCase& test) {
		for(const std::string stem : {"one", "two", "three", "four"}) test.write(stem + ".txt", "text of " + stem + "\n");
		test.write("blob.bin", std::string("a\0b\0c", 5));
	}

	// So no note that a file may still be written comes before the reply.
	void settle(testCase& test, const Strings& names) {
		for(const std::string& name : names) test.setTime(name, wallClock::now() - 60);
	}

	void wideText(testCase& test) {
		writeStems(test);
		const std::string text = "name,note\r\nalpha,zero\u200Bwidth\r\nbeta,plain\r\n";
		test.write("export.csv", "\xFF\xFE" + encoding::converted(text, "UTF-16LE", "UTF-8").value_or(""));
		const Strings five = {"one.txt", "two.txt", "export.csv", "three.txt", "four.txt"};
		settle(test, five);
		const mcpClient::reply run = basedTools(test).call("ft_show", {{"files", five}});
		test.check("ft_show decodes a UTF-16LE CRLF file among five and names its encoding", !run.isError
			&& run.says("export.csv: lines 1-3 of 3 (end of file), UTF-16LE decoded to UTF-8")
			&& run.says("2:alpha,zero\u200Bwidth") && run.says("CRLF line endings"), run.text);
		test.check("ft_show names the hidden character of the decoded file, and the file",
			run.says("note: export.csv: hidden characters: U+200B ZERO WIDTH SPACE at 2:11"), run.text);
		test.check("ft_show prints the other four files beside it",
			text::startsWith(run.text, "5 reads") && text::countOf(run.text, "1:text of ") == 4, run.text);
	}

	void unreadableFiles(testCase& test) {
		writeStems(test);
		settle(test, {"one.txt", "four.txt", "blob.bin"});
		const basedTools tools(test);
		const Json four = Json::list({"one.txt", "blob.bin", "missing.txt", "four.txt"});
		mcpClient::reply run = tools.call("ft_show", {{"files", four}});
		test.check("an unreadable file is reported on its own row and the others still print", !run.isError
			&& text::startsWith(run.text, "4 reads, 2 could not be read") && run.says("files[1]: ft: refusing binary file")
			&& run.says("files[2]: ") && run.says("1:text of one") && run.says("1:text of four"), run.text);
		run = tools.call("ft_show", {{"files", Json::list({"blob.bin", "missing.txt"})}});
		test.check("a files read fails only when no file could be read", run.isError && run.says("files[1]: "), run.text);
	}

	void rotations(testCase& test) {
		test.write("logs/gateway/app.log", "new\n");
		test.write("logs/gateway/app.log.1", "older\n");
		test.write("logs/gateway/app.log.2.gz", testArchives::gzip("oldest\n"));
		const mcpClient::reply run = basedTools(test).call("ft_show",
			{{"files", Json::list({"logs/gateway/app.log", "logs/gateway/app.log.1"})}});
		test.check("show of two rotations names the one left out, once", !run.isError && text::countOf(run.text,
			"logs/gateway/ also holds app.log.2.gz, older rotations of app.log not shown; ft_show reads .gz, so name them") == 1
			&& !run.says("holds app.log.1"), run.text);
	}

	const std::string BASELINE = "app:\n  name: storefront\ncache:\n  backend: redis\n  ttl: 600\n";
	const std::string TTL_NOTE = "differs from baseline/app.yaml (shown earlier) in 1 setting: cache.ttl 300 vs 600; "
		"ft_diff file=hosts/web2/app.yaml against=baseline/app.yaml compares them key by key";

	// The settings of web1 are the baseline's in another layout; those of web2 differ in one.
	void writeSettings(testCase& test) {
		test.write("baseline/app.yaml", BASELINE);
		test.write("hosts/web1/app.yaml", "cache:\n    ttl: 600\n    backend: 'redis'\napp:\n    name: storefront\n");
		test.write("hosts/web2/app.yaml", text::replace("ttl: 600", "ttl: 300", BASELINE));
	}

	void settingsReadLater(testCase& test) {
		writeSettings(test);
		const Json base = test.folder();
		const mcpCalls::toolCall readBaseline = {"ft_show", Json::object({{"base", base}, {"file", "baseline/app.yaml"}})};
		const mcpCalls::toolCall readHost = {"ft_show", Json::object({{"base", base}, {"file", "hosts/web2/app.yaml"}})};
		Strings texts = sessionTexts({readBaseline, readHost}, test.folder());
		test.check("a config file read in a later call is compared with the file of its name read before", texts.size() == 2
			&& !text::contains(textAt(texts, 0), "differs from") && text::contains(textAt(texts, 1), "note: " + TTL_NOTE),
			mcpCalls::shown(texts));
		const Json changed = Json::object({{"base", base}, {"file", "baseline/app.yaml"},
			{"content", text::replace("ttl: 600", "ttl: 900", BASELINE)}, {"force", true}});
		texts = sessionTexts({readBaseline, {"ft_write", changed}, readHost}, test.folder());
		test.check("a file changed since it was shown is compared as it is now", texts.size() == 3
			&& text::contains(textAt(texts, 2), "in 1 setting: cache.ttl 300 vs 900;"), mcpCalls::shown(texts));
	}

	// The notes on a file of this folder and name, read once it is written.
	std::string notesOnRead(testCase& test, mcpClient& server, const std::string& name, const std::string& content) {
		test.write(name, content);
		return text::join("", server.notesOf("ft_show", Json::object({{"file", test.pathOf(name)}}), "differs from"));
	}

	// A config file is compared with the oldest of its name the session keeps, which its last 200 are.
	void settingsKept(testCase& test) {
		constexpr int CONFIGS_KEPT = 200;
		mcpClient server(mcpSuite::serverOptions());
		for(int host = 0; host <= CONFIGS_KEPT; host++) {
			notesOnRead(test, server, "host" + std::to_string(host) + "/app.yaml", "port: " + std::to_string(host) + "\n");
		}
		std::string notes = notesOnRead(test, server, "web/app.yaml", "port: none\n");
		test.check("the session keeps the last config files read, the oldest forgotten past its bound",
			text::startsWith(notes, "differs from host1/app.yaml (shown earlier)"), notes);
		notesOnRead(test, server, "a/README.md", "port: 1\n");
		notes = notesOnRead(test, server, "b/README.md", "port: 2\n");
		test.check("the session keeps no file that is not a config file", notes.empty(), notes);
	}

	void settingsReadTogether(testCase& test) {
		writeSettings(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_show", {{"files", Json::list({"baseline/app.yaml", "hosts/web2/app.yaml"})}});
		test.check("a config file read after one of its name in the same call is compared with it, once", !run.isError
			&& text::countOf(run.text, "differs from") == 1 && run.says("note: hosts/web2/app.yaml: " + TTL_NOTE), run.text);
		const Json three = Json::list({"baseline/app.yaml", "hosts/web1/app.yaml", "hosts/web2/app.yaml"});
		run = tools.call("ft_show", {{"files", three}});
		test.check("several files of one name read in one call get one note naming the ft_diff call that compares them",
			!run.isError && text::countOf(run.text, "files named app.yaml") == 1
			&& run.says("note: 3 files named app.yaml; ft_diff file=hosts/web1/app.yaml against=baseline/app.yaml compares"
				" two of them key by key, not by eye"), run.text);
		test.check("a config file of the same settings in another layout says so",
			run.says("note: hosts/web1/app.yaml: holds the same settings as baseline/app.yaml (shown earlier): only layout,"
				" quoting, comments or key order differ"), run.text);
		const Json hostRead = Json::object({{"file", "hosts/web2/app.yaml"}, {"start", 1}, {"end", 2}});
		run = tools.call("ft_show", {{"reads", Json::list({Json::object({{"file", "baseline/app.yaml"}}), hostRead})}});
		test.check("reads of two files of one name get the same note",
			run.says("note: 2 files named app.yaml; ft_diff file=hosts/web2/app.yaml"), run.text);
	}

	void versionsReadTogether(testCase& test) {
		test.write("prices.v1.json", R"({"a":1,"b":2})");
		test.write("prices.v2.json", R"({"a":1})");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_show", {{"files", Json::list({"prices.v1.json", "prices.v2.json"})}});
		test.check("two versions of one settings file read in one call get the same note",
			run.says("note: 2 files named alike but for a number; ft_diff file=prices.v1.json against=prices.v2.json compares"
				" two of them key by key, not by eye"), run.text);
		test.write("rates.v9.json", R"({"a":1})");
		test.write("rates.v10.json", R"({"a":2})");
		const std::vector<Strings> orders = {{"rates.v10.json", "rates.v9.json"}, {"rates.v9.json", "rates.v10.json"}};
		for(const Strings& order : orders) {
			run = tools.call("ft_show", {{"files", order}});
			test.check("the lower version comes first in that call, read as " + text::join(", ", order),
				run.says("ft_diff file=rates.v9.json against=rates.v10.json compares"), run.text);
		}
	}

	void filteredReads(testCase& test) {
		writeSettings(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_show", {{"filter", "ttl"},
			{"files", Json::list({"baseline/app.yaml", "hosts/web2/app.yaml", "hosts/web1/app.yaml"})}});
		test.check("a filter over several files leads each kept line with its file, and leaves the notes as they are",
			!run.isError
			&& run.says("\nbaseline/app.yaml: 5:  ttl: 600\nhosts/web2/app.yaml: 5:  ttl: 300\n"
				"hosts/web1/app.yaml: 2:    ttl: 600\n")
			&& run.says("\nnote: hosts/web2/app.yaml: differs from"), run.text);
		run = tools.call("ft_show", {{"file", "baseline/app.yaml"}, {"filter", "ttl"}});
		test.check("a filter over one file keeps its lines bare", !run.isError && run.says("\n5:  ttl: 600\n"), run.text);
	}

	const testGroup GROUP("mcp", {{"a file in UTF-16", wideText}, {"unreadable files among others", unreadableFiles},
		{"rotations of a log", rotations}, {"settings read in a later call", settingsReadLater},
		{"settings a session keeps", settingsKept}, {"settings read together", settingsReadTogether},
		{"versions read together", versionsReadTogether}, {"a filter over reads", filteredReads}});
}
