// What ft http --compare says of two answers, made here without a server: where each side ended, bodies that differ far
// into a line, answers to HEAD, and the headers that tell two sites apart.
#include "ftReport.h"
#include "httpComparison.h"
#include "testCase.h"

namespace {
	using headerList = std::vector<std::pair<std::string, std::string>>;

	const std::string SITE_A = "http://a.test";
	const std::string SITE_B = "http://b.test";
	const std::string PLAIN = "text/plain";
	const std::string JSON = "application/json";

	httpReport reportOf(const httpRequest& request, const httpResponse& answer) {
		httpExchange exchange;
		exchange.hops = {answer};
		return httpReport(request, std::move(exchange), httpDisplay());
	}

	httpReport answered(const std::string& site, const headerList& headers, const std::string& body,
		const std::string& method = "GET") {
		httpRequest request;
		request.method = method;
		request.url = site + "/x";
		httpResponse answer;
		answer.url = request.url;
		answer.status = 200;
		answer.reason = "OK";
		answer.headers = headers;
		answer.body = body;
		return reportOf(request, answer);
	}

	// An answer after one redirect; host is the name asked for at the url's address, if any.
	httpReport redirected(const std::string& from, const std::string& to, const std::string& host = "") {
		httpRequest request;
		request.url = from;
		request.host = host;
		httpResponse first;
		first.url = from;
		first.status = 302;
		first.next = to;
		httpResponse last;
		last.url = to;
		last.status = 200;
		last.reason = "OK";
		last.headers = {{"content-type", PLAIN}};
		last.body = "same";
		httpExchange exchange;
		exchange.hops = {first, last};
		return httpReport(request, std::move(exchange), httpDisplay());
	}

	ftReport::answer compared(const httpReport& a, const httpReport& b) {
		ftReport::start(true);
		httpComparison(a, b).write();
		return ftReport::answerSoFar();
	}

	void says(testCase& test, const std::string& label, const ftReport::answer& answer, const std::string& words) {
		test.check(label, text::contains(answer.output, words), answer.output);
	}

	void endsElsewhere(testCase& test) {
		const httpReport stayed = answered(SITE_B, {{"content-type", PLAIN}}, "same");
		const ftReport::answer moved = compared(redirected(SITE_A + "/x", SITE_B + "/x"), stayed);
		says(test, "a redirect to the other site is a difference", moved, "A and B differ in final url");
		says(test, "and shows the whole url", moved, "final url:    A http://b.test/x, B /x\n");
		test.check("in the data too", text::contains(moved.data, "final url\thttp://b.test/x\t/x\n"), moved.data);
		says(test, "another port is another site",
			compared(redirected("http://a.test:8080/x", "http://a.test:8081/x"), stayed),
			"final url:    A http://a.test:8081/x, B /x\n");
		says(test, "so is https on a port of its own",
			compared(redirected("http://localhost:8080/x", "https://localhost:8443/x"), stayed),
			"final url:    A https://localhost:8443/x, B /x\n");
		says(test, "two sides that end at one url end at the same",
			compared(redirected(SITE_A + "/x", "http://login.test/"), redirected(SITE_B + "/x", "http://login.test/")),
			"final url:    http://login.test/ (both)\n");
	}

	void endsAtHome(testCase& test) {
		const httpReport other = redirected(SITE_B + "/x", SITE_B + "/y");
		const std::vector<std::pair<std::string, std::string>> moves = {{SITE_A + "/x", SITE_A + "/y"},
			{SITE_A + "/x", "http://A.test:80/y"}, {SITE_A + "/x", "https://a.test/y"},
			{SITE_A + "/x", "http://www.a.test/y"}, {"http://www.a.test/x", "https://a.test/y"},
			{"http://a.test:8080/x", "https://a.test/y"}, {"http://a.test:8080/x", "https://a.test:8080/y"}};
		for(const auto& [from, to] : moves) {
			const ftReport::answer answer = compared(redirected(from, to), other);
			says(test, from + " to " + to + " stays on its site", answer, "final url:    /y (both)\n");
			says(test, "and the sites match", answer, "A and B match");
		}
		says(test, "a name asked for at an address is the site as well",
			compared(redirected("http://127.0.0.1/x", "http://dev.test/y", "dev.test"), other),
			"final url:    /y (both)\n");
	}

	void farIntoLines(testCase& test) {
		const std::string start = text::repeat("s", 300);
		const ftReport::answer lines = compared(answered(SITE_A, {{"content-type", PLAIN}}, start + "left"),
			answered(SITE_B, {{"content-type", PLAIN}}, start + "right"));
		const std::string shownStart = "…" + text::repeat("s", 40);
		says(test, "a long line is shown from before its first difference", lines, "  A 1: " + shownStart + "left\n");
		says(test, "and the line beside it from the same place", lines, "  B 1: " + shownStart + "right\n");
		test.same("the data has the lines whole", lines.data.substr(lines.data.find("line 1")),
			"line 1\t" + start + "left\t" + start + "right\n");
		const std::string accents = text::repeat("é", 200);
		says(test, "no character is cut", compared(answered(SITE_A, {}, accents + "é"), answered(SITE_B, {}, accents + "è")),
			"  A 1: …" + text::repeat("é", 20) + "é\n");
		says(test, "a difference near the start is shown from the start",
			compared(answered(SITE_A, {}, "1" + start), answered(SITE_B, {}, "2" + start)),
			"  A 1: 1" + text::repeat("s", 159) + "…\n  B 1: 2" + text::repeat("s", 159) + "…\n");
	}

	void farIntoValues(testCase& test) {
		const std::string start = text::repeat("s", 300);
		const headerList json = {{"content-type", JSON}};
		const ftReport::answer late = compared(answered(SITE_A, json, "{\"k\":\"" + start + "left\"}"),
			answered(SITE_B, json, "{\"k\":\"" + start + "right\"}"));
		const std::string shownStart = "…" + text::repeat("s", 40);
		says(test, "long values are shown from before their first difference", late,
			"  changed  k: A " + shownStart + "left\", B " + shownStart + "right\"\n");
		test.check("the data has the values whole",
			text::contains(late.data, "k\t\"" + start + "left\"\t\"" + start + "right\"\n"), late.data);
		says(test, "a long value leaves room for the other",
			compared(answered(SITE_A, json, "{\"k\":\"" + start + "\"}"), answered(SITE_B, json, "{\"k\":7}")),
			"  changed  k: A \"" + text::repeat("s", 159) + "…, B 7\n");
	}

	void pastTheShown(testCase& test) {
		Strings numbersA;
		Strings numbersB;
		for(int number = 0; number < 20; number++) {
			numbersA.push_back(std::to_string(number));
			numbersB.push_back(std::to_string(number + 100));
		}
		const ftReport::answer keys = compared(
			answered(SITE_A, {{"content-type", JSON}}, "[" + text::join(",", numbersA) + "]"),
			answered(SITE_B, {{"content-type", JSON}}, "[" + text::join(",", numbersB) + "]"));
		test.check("the keys past those shown are in the data", text::contains(keys.data, "[19]\t19\t119\n")
			&& !text::contains(keys.output, "[19]"), keys.data);
		test.same("and counted", keys.notes, Strings{"5 more keys differ"});
		const ftReport::answer lines = compared(answered(SITE_A, {}, text::join("\n", numbersA)),
			answered(SITE_B, {}, text::join("\n", numbersB)));
		test.check("so are the lines", text::contains(lines.data, "line 20\t19\t119\n")
			&& !text::contains(lines.output, " 20: "), lines.data);
		test.same("and counted too", lines.notes, Strings{"16 more differing lines"});
	}

	void headAnswers(testCase& test) {
		const auto sized = [](const std::string& site, const std::string& size) {
			headerList headers = {{"content-type", PLAIN}};
			if(!size.empty()) headers.emplace_back("content-length", size);
			return answered(site, headers, "", "HEAD");
		};
		const ftReport::answer same = compared(sized(SITE_A, "5000"), sized(SITE_B, "5000"));
		says(test, "two answers to HEAD match without a body", same, "A and B match: 200, text/plain, no body (HEAD)\n");
		says(test, "with the size they announce", same, "size:         5000 bytes (both)\n");
		says(test, "and no word of a same body", same, "body:         no body (HEAD)\n");
		const ftReport::answer apart = compared(sized(SITE_A, "5000"), sized(SITE_B, "5001"));
		says(test, "announced sizes that differ are a difference", apart, "A and B differ in size\n");
		says(test, "shown to the byte", apart, "size:         A 5000 bytes, B 5001 bytes\n");
		test.check("and given in the data", text::contains(apart.data, "size\t5000\t5001\n"), apart.data);
		says(test, "a size only one side announces", compared(sized(SITE_A, ""), sized(SITE_B, "0")),
			"size:         A not announced, B 0 bytes\n");
		says(test, "a size neither announces", compared(sized(SITE_A, ""), sized(SITE_B, "")),
			"size:         not announced (both)\n");
	}

	void jsonOnOneSide(testCase& test) {
		const std::string bodyA = R"({"n":1,"same":true})";
		const std::string bodyB = R"({"same":true,"n":2})";
		says(test, "JSON sent as text by A is compared by its keys",
			compared(answered(SITE_A, {{"content-type", PLAIN}}, bodyA), answered(SITE_B, {{"content-type", JSON}}, bodyB)),
			"body: JSON, 1 key differs:\n  changed  n: A 1, B 2\n");
		says(test, "and by B as well",
			compared(answered(SITE_A, {{"content-type", JSON}}, bodyA), answered(SITE_B, {{"content-type", PLAIN}}, bodyB)),
			"body: JSON, 1 key differs:\n");
		says(test, "text on both sides is compared as text",
			compared(answered(SITE_A, {{"content-type", PLAIN}}, bodyA), answered(SITE_B, {{"content-type", PLAIN}}, bodyB)),
			"body: the text differs from line 1");
		says(test, "and so is what does not parse",
			compared(answered(SITE_A, {{"content-type", PLAIN}}, "down"), answered(SITE_B, {{"content-type", JSON}}, bodyB)),
			"body: the text differs from line 1");
	}

	void charsets(testCase& test) {
		const auto typed = [](const std::string& site, const std::string& type) {
			return answered(site, {{"content-type", type}}, "same");
		};
		const ftReport::answer apart = compared(typed(SITE_A, "text/html; charset=\"ISO-8859-1\""),
			typed(SITE_B, "text/html;charset=UTF-8"));
		says(test, "charsets that differ are a difference", apart, "A and B differ in content-type");
		says(test, "and are shown", apart,
			"content-type: A text/html; charset=iso-8859-1, B text/html; charset=utf-8\n");
		const ftReport::answer same = compared(typed(SITE_A, "text/html; charset=utf8"),
			typed(SITE_B, "text/html; Charset='UTF-8'"));
		says(test, "one charset written in two ways is no difference", same, "A and B match");
		says(test, "and is not shown", same, "content-type: text/html (both)\n");
		says(test, "nor is a charset only one side names",
			compared(typed(SITE_A, "text/html"), typed(SITE_B, "text/html; charset=latin1")), "A and B match");
		says(test, "types that differ stand without theirs",
			compared(typed(SITE_A, "text/html; charset=latin1"), typed(SITE_B, "text/plain; charset=utf-8")),
			"content-type: A text/html, B text/plain\n");
	}

	void severalCacheHeaders(testCase& test) {
		const ftReport::answer apart = compared(
			answered(SITE_A, {{"cache-control", "private"}, {"cache-control", "no-store"}}, "same"),
			answered(SITE_B, {{"cache-control", "private"}}, "same"));
		says(test, "every cache-control line counts", apart, "A and B differ in cache-control");
		says(test, "and is shown", apart, "cache-control:A private, no-store, B private\n");
	}

	const testGroup GROUP("defects", {{"http compare of a side that ends elsewhere", endsElsewhere},
		{"http compare of redirects within a site", endsAtHome}, {"http compare far into a line", farIntoLines},
		{"http compare far into a value", farIntoValues}, {"http compare past what is shown", pastTheShown},
		{"http compare of HEAD", headAnswers}, {"http compare of JSON on one side", jsonOnOneSide},
		{"http compare of charsets", charsets}, {"http compare of several cache headers", severalCacheHeaders}});
}
