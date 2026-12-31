// What the advisors on a session's calls read of the files a call names: nothing of a pipe, and of a file no more than
// the advice needs.
#include "files.h"
#include "serverChecks.h"

#include <algorithm>

using serverChecks::atHome;

namespace {
	// Far more than these calls take, and far less than the server would hang.
	constexpr double MOST_SECONDS = 20;
	const std::string POLLED = "this file's end was read";

	Json replaced(const std::string& anchor, const std::string& with) {
		return Json::object({{"op", "replace"}, {"anchor", anchor}, {"with", with}});
	}

	// The text of the answer to one call, '' when none comes in time.
	std::string answerInTime(mcpClient& server, const std::string& tool, const Json& arguments) {
		server.ask(tool, arguments);
		const Json content = server.nextReply(MOST_SECONDS)["result"]["content"];
		if(content.size() == 0) return "";
		return content.at(0)["text"].text();
	}

	void refusedBatch(testCase& test) {
		test.makePipe("p");
		const std::string path = test.pathOf("p");
		const Json first = replaced("one", "first");
		mcpClient server(atHome(test));
		const std::string refusal = answerInTime(server, "ft_batch",
			Json::object({{path, Json::list({first, replaced("two", "second")})}}));
		if(refusal.empty()) test.stop("no answer to a batch on a named pipe");
		test.check("a batch on a named pipe is refused", text::contains(refusal, path), refusal);

		if(!files::removeFile(path)) test.stop("the pipe cannot be removed");
		test.write("p", "one\ntwo\n");
		const std::string written = answerInTime(server, "ft_batch", Json::object({{path, Json::list({first})}}));
		test.same("a file in the pipe's place is edited", test.read("p"), "first\ntwo\n");
		test.check("and what was refused on the pipe is not missing from it",
			!written.empty() && !text::contains(written, "is not finished"), written);
	}

	void rangeOfAPipe(testCase& test) {
		test.write("a.txt", "one\n");
		test.makePipe("pipe");
		mcpClient server(atHome(test));
		const std::string shown = answerInTime(server, "ft_show",
			Json::object({{"files", Json::list({"a.txt", "pipe"})}, {"end", 5}}));
		test.check("a file and a named pipe shown to a line are answered", text::contains(shown, "one"), shown);
	}

	Json readTo(int line) {
		return Json::object({{"file", "app.log"}, {"end", line}});
	}

	// The lines are counted anew by each call, as the file grows between them.
	void rangesOfAGrowingFile(testCase& test) {
		test.write("app.log", "one\n");
		mcpClient server(atHome(test));
		server.call("ft_show", readTo(1));
		test.write("app.log", "one\ntwo\n");
		const mcpClient::reply before = server.call("ft_show", readTo(1));
		test.check("a range that ends before the lines a file has got is no poll", !before.says(POLLED), before.text);
		const mcpClient::reply whole = server.call("ft_show", readTo(2));
		test.check("one that ends with them is", whole.says(POLLED), whole.text);
	}

	// The least processor time of a few calls that show 40 ranges of the file.
	double secondsOfRanges(mcpClient& server, const std::string& file) {
		Json reads = Json::list();
		for(int line = 1; line <= 40; line++) {
			reads.push(Json::object({{"file", file}, {"start", line * 10}, {"end", line * 10}}));
		}
		double least = MOST_SECONDS;
		for(int again = 0; again < 3; again++) {
			least = std::min(least, server.measured("ft_show", Json::object({{"reads", reads}})).second);
		}
		return least;
	}

	// The lines of a file past 8 MB are not counted, so showing it costs what ft itself takes.
	void rangesOfALargeFile(testCase& test) {
		const std::string line = text::repeat("x", 63) + "\n";
		test.write("counted.txt", text::repeat(line, 131072));
		test.write("uncounted.txt", text::repeat(line, 131073));
		mcpClient server(atHome(test));
		const double uncounted = secondsOfRanges(server, "uncounted.txt");
		const double counted = secondsOfRanges(server, "counted.txt");
		test.check("the lines of a file are counted once for all its ranges", counted < uncounted + 0.3,
			text::format("%.3f, uncounted %.3f", counted, uncounted));
	}

	// The PCRE of the ft_wait call that a second such grep of a growing log is told.
	std::string waitedFor(testCase& test, const Json::Object& options) {
		test.write("live.log", "starting\n");
		const Json grep = Json::object({{"files", Json::list({"live.log"})}}).with(options);
		mcpClient server(atHome(test));
		server.call("ft_grep", grep);
		test.write("live.log", "starting\nmore\n");
		const std::string second = server.call("ft_grep", grep).text;
		const std::string label = "ft_wait line=";
		const std::size_t found = second.find(label);
		if(found == text::npos) test.stop("no ft_wait call is named: " + second);
		const std::size_t start = found + label.size();
		return Json::parse(second.substr(start, second.find(" in=", start) - start)).value.text();
	}

	bool isMetBy(testCase& test, const std::string& pattern, const std::string& content) {
		test.write("waited.log", content);
		const mcpClient::reply answer = mcpClient::callAlone("ft_wait", Json::object({{"line", pattern},
			{"in", "waited.log"}, {"from_start", true}, {"timeout", 1}}), atHome(test));
		return answer.says("met after") && !answer.says("not met");
	}

	void wholeWords(testCase& test) {
		const std::string word = waitedFor(test, {{"pattern", "up|on"}, {"word", true}});
		test.check("the wait for a word does not end on a longer one", !isMetBy(test, word, "updated\nonce\n"), word);
		test.check("but on the word", isMetBy(test, word, "it is up\n"), word);
		test.check("in its own case", !isMetBy(test, word, "it is UP\n"), word);

		const std::string literal = waitedFor(test,
			{{"pattern", "v1.0"}, {"word", true}, {"fixed", true}, {"ignore_case", true}});
		test.check("a literal word of any case is waited for as such", isMetBy(test, literal, "now V1.0 runs\n"), literal);
		test.check("and stays literal", !isMetBy(test, literal, "now v1x0 runs\n"), literal);
		test.check("and whole", !isMetBy(test, literal, "now v1.01 runs\n"), literal);
	}

	const testGroup GROUP("server", {{"a refused batch on a named pipe", refusedBatch},
		{"a range of a named pipe", rangeOfAPipe}, {"ranges of a growing file", rangesOfAGrowingFile},
		{"many ranges of a large file", rangesOfALargeFile, company::none},
		{"a repeated grep for a whole word", wholeWords}});
}
