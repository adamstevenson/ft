// How ft http reads bodies: nested JSON, charsets by the names browsers know, byte order marks and old references; and
// what a comparison sends and says.
#include "fakeServers.h"
#include "files.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	// Each path is a body with its Content-Type.
	using Pages = std::map<std::string, std::pair<std::string, std::string>>;

	fakeServer serving(const Pages& pages) {
		return fakeServer::web([pages](const webRequest& request) -> webReply {
			const auto& [type, body] = pages.at(request.path);
			return {.headers = {{"Content-Type", type}}, .body = body};
		});
	}

	void nestedJson(testCase& test) {
		const std::string inner = "\"" + text::repeat("x", 5000000) + "\"";
		constexpr int DEPTH = 300;
		const fakeServer site = serving({
			{"/deep", {"application/json", text::repeat("{\"a\":", DEPTH) + inner + text::repeat("}", DEPTH)}}});
		const programAnswer run = test.ft({"http", site.url() + "/deep"});
		test.same("a deeply nested JSON body is laid out", run.exit, 0);
		test.inTime("quickly", run, 4);
		// The string, then the brackets, key, line ends and indentation of every level, less the 4,000 bytes shown.
		const std::size_t left = inner.size() + 9 * DEPTH + 4 * DEPTH * DEPTH - 4000;
		test.check("and what is left out is counted", run.says("note: " + std::to_string(left) + " more bytes"),
			text::join("\n", run.notes()));
	}

	void namedCharsets(testCase& test) {
		const std::string western = "it\x92s caf\xE9 \x80 5";
		const fakeServer site = serving({{"/jis", {"text/plain; charset=iso-2022-jp", "\x1B$B$BF|K\\8l\x1B(B"}},
			{"/ascii", {"text/plain; charset=us-ascii", western}}, {"/latin1", {"text/plain; charset=latin1", western}},
			{"/gb2312", {"text/plain; charset=gb2312", "\xD6\xD0\xCE\xC4\xE9" "F\xBB\xF9"}}});
		const std::vector<std::pair<std::string, std::string>> shown = {{"/jis", "日本語"}, {"/ascii", "it’s café € 5"},
			{"/latin1", "it’s café € 5"}, {"/gb2312", "中文镕基"}};
		for(const auto& [path, words] : shown) {
			test.answers("http reads " + path + " as a browser does", test.ft({"http", site.url() + path}), 0, words);
		}
	}

	void markedJson(testCase& test) {
		const fakeServer site = serving({{"/marked", {"application/json", "\xEF\xBB\xBF{\"a\": [1, 2, 3]}"}}});
		const programAnswer run = test.ft({"http", site.url() + "/marked"});
		test.check("http lays out JSON that begins with a byte order mark", run.says("{\"a\":[1,2,3]}")
			&& !run.says("not valid JSON"), run.all());
		const programAnswer pages = test.ft({"http", "--paginate", "3", site.url() + "/marked"});
		test.check("and counts the items of such a page", pages.says("3 items") && !pages.says("not JSON"),
			pages.all());
	}

	void oldReferences(testCase& test) {
		const fakeServer site = serving({{"/old", {"text/html",
			"<title>It&#146;s</title><p>don&#146;t &#x96; stop&#129;</p>"}}});
		const programAnswer run = test.ft({"http", site.url() + "/old"});
		test.check("a reference from 128 to 159 is a character of windows-1252", run.says("It’s")
			&& run.says("don’t – stop&#129;"), run.all());
	}

	void comparedHosts(testCase& test) {
		const auto handler = [](const webRequest& request) -> webReply {
			return {.headers = {{"Content-Type", "text/plain"}}, .body = "host " + request.header("Host")};
		};
		const fakeServer first = fakeServer::web(handler);
		const fakeServer second = fakeServer::web(handler);
		const programAnswer run = test.ft({"http", "--headers", "--compare", second.url(), first.url() + "/host"},
			{.input = "Host: dev.test\n"});
		test.check("a Host header goes to the first site alone", run.says("host dev.test")
			&& run.says("host 127.0.0.1:" + second.portText()), run.all());
	}

	void sameValues(testCase& test) {
		const fakeServer first = serving({{"/order", {"application/json", R"({"a":1,"b":2})"}}});
		const fakeServer second = serving({{"/order", {"application/json", R"({"b":2, "a":1})"}}});
		test.answers("http compare says when only the bytes of two JSON bodies differ",
			test.ft({"http", "--compare", second.url(), first.url() + "/order"}), 0,
			"the bytes differ, the JSON values are the same");
	}

	void refusedSave(testCase& test) {
		if(::getuid() == 0) return;
		const fakeServer site = serving({{"/", {"text/plain", "body"}}});
		test.makeFolder("closed", 0555);
		test.answers("a body that cannot be saved is told with the reason",
			test.ft({"http", "--save", "closed/x", site.url() + "/"}), 1, "closed/x: Permission denied");
		test.write("kept/open", "old");
		test.check("closed", files::setMode(test.pathOf("kept"), 0555));
		test.answers("a file that may be written is, also in a closed folder",
			test.ft({"http", "--save", "kept/open", "--force", site.url() + "/"}), 0, "the whole body");
		test.same("whole", test.read("kept/open"), "body");
		test.check("opened", files::setMode(test.pathOf("kept"), 0755));
	}

	void fileMadeMeanwhile(testCase& test) {
		const std::string late = test.pathOf("late.txt");
		const std::string linked = test.pathOf("linked.txt");
		const fakeServer site = fakeServer::web([late, linked](const webRequest&) -> webReply {
			if(!files::write(late, "late") || !files::write(linked, "late")) return {.status = 500};
			return {.headers = {{"Content-Type", "text/plain"}}, .body = "body"};
		});
		test.answers("a file made during the download is not replaced",
			test.ft({"http", "--save", "late.txt", site.url() + "/"}), 1, "another program made the file meanwhile");
		test.same("and keeps its content", test.read("late.txt"), "late");
		test.check("gone", files::removeFile(linked));
		test.makeLink("linked.txt", "link");
		test.answers("nor is one that a link leads to", test.ft({"http", "--save", "link", site.url() + "/"}), 1,
			"another program made the file meanwhile");
		test.same("which keeps its content too", test.read("linked.txt"), "late");
		test.answers("force replaces it", test.ft({"http", "--save", "link", "--force", site.url() + "/"}), 0,
			"the whole body");
		test.check("and leaves the link", files::isLink("link") && test.read("linked.txt") == "body");
	}

	void linksToNowhere(testCase& test) {
		const fakeServer site = serving({{"/", {"text/plain", "body"}}});
		for(const Strings& force : {Strings{}, Strings{"--force"}}) {
			const std::string number = std::to_string(force.size());
			test.makeLink("made" + number, "link" + number);
			Strings call = {"http", "--save", "link" + number};
			call.insert(call.end(), force.begin(), force.end());
			call.push_back(site.url() + "/");
			test.answers("a link to a file that is not there yet makes it", test.ft(call), 0, "the whole body");
			test.same("where it leads", test.read("made" + number), "body");
		}
		test.makeLink("loop", "loop");
		test.answers("a link to itself is refused", test.ft({"http", "--save", "loop", "--force", site.url() + "/"}), 1,
			"symlink loop");
	}

	// A limit on the size of files stands in for a full disk.
	void saveInPlaceThatFails(testCase& test) {
		if(::getuid() == 0) return;
		const fakeServer site = serving({{"/large", {"text/plain", text::repeat("0123456789\n", 300000)}},
			{"/small", {"text/plain", "body"}}});
		const std::string old = text::repeat("old\n", 1250);
		test.write("kept/open", old);
		test.check("closed", files::setMode(test.pathOf("kept"), 0555));
		const auto savedUnderLimit = [&](const std::string& path) {
			return programAnswer::of({"bash", "-c", "trap '' XFSZ; ulimit -f 1000; exec \"$0\" \"$@\"",
				builtPrograms::path("ft"), "http", "--save", "kept/open", "--force", site.url() + path});
		};
		test.answers("a save in place without room for it fails", savedUnderLimit("/large"), 1,
			"File too large; it keeps its old content");
		test.check("and costs nothing of the old content", test.read("kept/open") == old);
		test.answers("one with room is made", savedUnderLimit("/small"), 0, "the whole body");
		test.same("and leaves nothing of a longer old content", test.read("kept/open"), "body");
		test.check("opened", files::setMode(test.pathOf("kept"), 0755));
	}

	const testGroup GROUP("defects", {{"nested JSON bodies", nestedJson},
		{"charsets by their other names", namedCharsets}, {"JSON with a byte order mark", markedJson},
		{"references of old pages", oldReferences},
		{"the Host of a comparison", comparedHosts}, {"JSON in another order", sameValues},
		{"a body that cannot be saved", refusedSave}, {"a file made during a download", fileMadeMeanwhile},
		{"a body saved through a link to nowhere", linksToNowhere},
		{"a save in place that fails", saveInPlaceThatFails}});
}
