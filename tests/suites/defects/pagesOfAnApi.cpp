// The pages ft http follows: next links that redirect, first pages with nothing in them, errors that say why, and next
// pages named in the body alone; and the host and the compare base it refuses.
#include "fakeServers.h"
#include "ftReport.h"
#include "httpPagination.h"
#include "testCase.h"

#include <map>

namespace {
	const std::string SITE = "http://api.test";
	const std::string JSON_TYPE = "application/json";
	constexpr std::size_t MOST_PAGES = 9;

	// One path's answer, the next page in its Link header when it has one.
	struct apiPage {
		std::string body;
		std::string next = "";
		int status = 200;
		std::string type = JSON_TYPE;
		std::string redirectsTo = "";
	};
	using apiPages = std::map<std::string, apiPage>;

	httpResponse answerOf(const apiPages& pages, const std::string& path) {
		const apiPage& page = pages.at(path);
		httpResponse answer;
		answer.url = SITE + path;
		answer.status = page.status;
		answer.reason = "Reason";
		answer.headers.emplace_back("content-type", page.type);
		if(!page.next.empty()) answer.headers.emplace_back("link", "<" + page.next + ">; rel=\"next\"");
		answer.body = page.body;
		if(!page.redirectsTo.empty()) answer.next = SITE + page.redirectsTo;
		return answer;
	}

	// What paginate answers for these pages, sent by no server.
	std::string paginated(const apiPages& pages, const std::string& start, std::size_t maxBody = 2000) {
		httpRequest request;
		request.url = SITE + start;
		httpDisplay display;
		display.maxBody = maxBody;
		display.maxJson = maxBody;
		httpPagination pagination(request, display, [&pages](const httpRequest& asked) {
			std::string url = asked.start;
			if(url.empty()) url = asked.url;
			httpExchange exchange;
			exchange.hops.push_back(answerOf(pages, url.substr(SITE.size())));
			while(!exchange.hops.back().next.empty()) {
				exchange.hops.push_back(answerOf(pages, exchange.hops.back().next.substr(SITE.size())));
			}
			return exchange;
		});
		ftReport::start(true);
		pagination.read(MOST_PAGES);
		ftReport::finish();
		return ftReport::answerSoFar().output;
	}

	void holds(testCase& test, const std::string& label, const std::string& answer, const std::string& words) {
		test.check(label, text::contains(answer, words), answer);
	}

	void lacks(testCase& test, const std::string& label, const std::string& answer, const std::string& words) {
		test.check(label, !text::contains(answer, words), answer);
	}

	const apiPages REDIRECTED = {{"/list", {.body = "[1,2]", .next = "/latest"}},
		{"/latest", {.body = "", .status = 302, .redirectsTo = "/list"}}};

	void redirectedPages(testCase& test) {
		const std::string back = paginated(REDIRECTED, "/list");
		holds(test, "a next link that redirects to a page that was read adds no page", back, "1 page, 2 items");
		holds(test, "and is told", back, "the pages stop early: page 1 links to " + SITE + "/latest, which redirects to "
			+ SITE + "/list, which was read already");
		const std::string again = paginated({{"/1", {.body = "[1]", .next = "/more"}},
			{"/more", {.body = "", .status = 302, .redirectsTo = "/2"}}, {"/2", {.body = "[2]", .next = "/more"}}}, "/1");
		holds(test, "a page behind a redirect is read", again, "2 pages, 2 items");
		holds(test, "and the link that led to it is not followed twice", again,
			"page 2 links to " + SITE + "/more, which was read already");
	}

	const apiPages EMPTY_FIRST = {{"/1", {.body = R"({"errors":[],"data":[]})", .next = "/2"}},
		{"/2", {.body = R"({"errors":[],"data":[1,2]})", .next = "/3"}},
		{"/3", {.body = R"({"errors":["a","b","c"],"data":[3]})"}}};

	void emptyFirstPage(testCase& test) {
		const std::string answer = paginated(EMPTY_FIRST, "/1");
		holds(test, "the first page with an item tells which member pages", answer,
			"3 pages, 3 items in data[*] (0 + 2 + 1)");
		holds(test, "and its items are shown", answer, "joined:\n[1,2,3]");
		holds(test, "pages without an item keep the member they name",
			paginated({{"/1", {.body = R"({"data":[]})", .next = "/2"}}, {"/2", {.body = R"({"total":0})"}}}, "/1"),
			"2 pages, 0 items in data[*] (0 + 0)");
		holds(test, "a list after an object without items is read as one",
			paginated({{"/1", {.body = R"({"data":[]})", .next = "/2"}}, {"/2", {.body = "[1]"}}}, "/1"),
			"2 pages, 1 item in the body (0 + 1)");
	}

	apiPages refusedWith(const std::string& body, const std::string& type) {
		return {{"/1", {.body = "[1]", .next = "/2"}}, {"/2", {.body = body, .status = 403, .type = type}}};
	}

	void refusedPages(testCase& test) {
		const std::string refusal = "page answered 403 Reason";
		const std::string body = "{\n  \"message\": \"rate limit exceeded\"\n}\n";
		holds(test, "a page that is refused says why, on one line", paginated(refusedWith(body, JSON_TYPE), "/1"),
			refusal + ": { \"message\": \"rate limit exceeded\" }\n");
		holds(test, "a long reason is clipped to 200 bytes",
			paginated(refusedWith(std::string(500, 'x'), "text/plain"), "/1"),
			refusal + ": " + std::string(200, 'x') + "…\n");
		holds(test, "not with max_body=0", paginated(refusedWith(body, JSON_TYPE), "/1", 0), refusal + "\n");
		holds(test, "a page of HTML is no reason",
			paginated(refusedWith("<h1>Forbidden</h1>", "text/html; charset=utf-8"), "/1"), refusal + "\n");
		holds(test, "nor is one without its type",
			paginated(refusedWith("\n<!DOCTYPE html><h1>Forbidden</h1>", ""), "/1"), refusal + "\n");
		holds(test, "nor an empty body", paginated(refusedWith(" \n", JSON_TYPE), "/1"), refusal + "\n");
		holds(test, "nor binary data", paginated(refusedWith(std::string("a\0b", 3), "image/png"), "/1"), refusal + "\n");
	}

	const std::string ONLY_LINKS = "only Link rel=next is followed";

	void nextInTheBody(testCase& test) {
		holds(test, "a next url in the body is named",
			paginated({{"/1", {.body = R"({"next":"http://api.test/2?a=b","results":[1]})"}}}, "/1"),
			"note: page 1 names " + SITE + "/2?a=b as its next page in the body, and " + ONLY_LINKS
				+ "; url= reads on from there\n");
		holds(test, "so is next_url, whole", paginated({{"/1", {.body = R"({"next_url":"/2","results":[1]})"}}}, "/1"),
			"page 1 names " + SITE + "/2 as its next page");
		holds(test, "after pages with a Link header too", paginated({{"/1", {.body = "[1]", .next = "/2"}},
			{"/2", {.body = R"({"next":"/3"})"}}}, "/1"), "page 2 names " + SITE + "/3 as its next page");
		for(const std::string next : {"null", "\"\"", "2", "\"Tuesday\"", "\"/1\""}) {
			lacks(test, "but not next: " + next,
				paginated({{"/1", {.body = "{\"next\":" + next + ",\"results\":[1]}"}}}, "/1"), ONLY_LINKS);
		}
		lacks(test, "nor one beside a Link header", paginated({{"/1", {.body = R"({"next":"/2"})", .next = "/2"}},
			{"/2", {.body = R"({"next":null,"results":[1]})"}}}, "/1"), ONLY_LINKS);
	}

	// The same pages from a server.
	void servedPages(testCase& test) {
		apiPages pages = REDIRECTED;
		pages.insert(EMPTY_FIRST.begin(), EMPTY_FIRST.end());
		pages["/refused"] = {.body = R"({"message":"no such key"})", .status = 403};
		pages["/named"] = {.body = R"({"next_url":"/2","results":[1]})"};
		const fakeServer site = fakeServer::web([pages](const webRequest& request) -> webReply {
			const apiPage& page = pages.at(request.path);
			webReply reply = {.status = page.status, .headers = {{"Content-Type", page.type}}, .body = page.body};
			if(!page.next.empty()) reply.headers.emplace_back("Link", "<" + page.next + ">; rel=\"next\"");
			if(!page.redirectsTo.empty()) reply.headers.emplace_back("Location", page.redirectsTo);
			return reply;
		});
		const std::vector<std::pair<std::string, std::string>> answers = {
			{"/list", "which redirects to " + site.url() + "/list, which was read already"},
			{"/1", "3 pages, 3 items in data[*] (0 + 2 + 1)"}, {"/refused", R"(: {"message":"no such key"})"},
			{"/named", "page 1 names " + site.url() + "/2 as its next page"}};
		for(const auto& [path, words] : answers) {
			test.answers("paginate of " + path, test.ft({"http", "--paginate", "9", site.url() + path}), 0, words);
		}
	}

	// Nothing takes a connection on port 1, so a request that is sent gets no response, with exit 2.
	const std::string NOWHERE = "http://127.0.0.1:1";

	void hostNames(testCase& test) {
		for(const std::string host : {"https://shop.test", "shop.test/admin", "shop.test?a", "shop.test#a", "me@shop.test",
			"shop test", "shop.test\tb"}) {
			test.answers("host refuses " + host, test.ft({"http", "--host", host, NOWHERE + "/"}), 1,
				"host '" + host + "' is not a host name");
		}
		for(const std::string host : {"shop.test", "shop.test:8080", "[::1]:8080"}) {
			test.answers("host takes " + host, test.ft({"http", "--host", host, NOWHERE + "/"}), 2,
				"(Host: " + host + ") → no response");
		}
	}

	void compareBases(testCase& test) {
		for(const std::string& base : {NOWHERE + "/?a=b", NOWHERE + "#top", std::string("127.0.0.1:1/b?a")}) {
			test.answers("compare refuses " + base, test.ft({"http", "--compare", base, NOWHERE + "/x"}), 1,
				"has a ? or #");
		}
		test.answers("compare reads a base without its scheme as the url is",
			test.ft({"http", "--compare", "127.0.0.1:1/b/", "127.0.0.1:1/x"}), 2, "B: GET " + NOWHERE + "/b/x → no response");
		test.answers("and refuses what is no web address", test.ft({"http", "--compare", "ftp://b.test", NOWHERE + "/x"}),
			1, "'ftp://b.test' is not an http:// or https:// URL");
	}

	const testGroup GROUP("defects", {{"next pages that redirect", redirectedPages},
		{"a first page without items", emptyFirstPage}, {"pages that are refused", refusedPages},
		{"next pages named in the body", nextInTheBody}, {"pages of an API, served", servedPages},
		{"host names of ft http", hostNames}, {"bases of http compare", compareBases}});
}
