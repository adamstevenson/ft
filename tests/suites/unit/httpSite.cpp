#include "httpSite.h"

#include "json.h"
#include "regex.h"
#include "wallClock.h"

#include <map>

namespace {
	using pageMaker = std::function<webReply(const webRequest&)>;

	constexpr double SLOW_SECONDS = 60;
	const std::string PLAIN_TEXT = "text/plain";
	const std::string JSON_TYPE = "application/json";

	webReply redirect(const std::string& location, int status = 302) {
		return {.status = status, .headers = {{"Location", location}}};
	}

	webReply json(const Json& value) {
		return {.headers = {{"Content-Type", JSON_TYPE}}, .body = value.plain()};
	}

	webReply plainText(const std::string& body) {
		return {.headers = {{"Content-Type", PLAIN_TEXT}}, .body = body};
	}

	std::string localhost(const webRequest& request) {
		return "http://localhost:" + std::to_string(request.port);
	}

	std::string sentOr(const webRequest& request, const std::string& header, const std::string& without) {
		const std::string sent = request.header(header);
		if(sent.empty()) return without;
		return sent;
	}

	webReply namesTools(const webRequest&) {
		webReply reply = json(Json::object({{"name", "ft"}, {"tools", Json::list({"http", "grep"})}}));
		reply.headers.emplace_back("X-App-Version", "2.4.1");
		return reply;
	}

	webReply largePage(const webRequest&) {
		return {.headers = {{"Content-Type", "text/html; charset=utf-8"}, {"Set-Cookie", "session=secret123; path=/"},
				{"X-Custom", "one"}},
			.body = "<!doctype html><html><head><title>Big &amp; Page</title><style>.x{color:red}</style>"
				"<script>var hidden = 1;</script></head><body><h1>Welcome</h1>"
				+ text::repeat("<p>lorem ipsum dolor sit amet</p>", 500) + "</body></html>"};
	}

	webReply services(const webRequest&) {
		constexpr int SERVICES = 16;
		Json list = Json::list();
		for(int index = 0; index < SERVICES; index++) {
			const std::string name = text::format("svc-%02d", index);
			const std::string host = "https://" + name + ".internal.example.test/";
			list.push(Json::object({{"name", name}, {"version", "1." + std::to_string(index) + ".0"},
				{"healthy", index % 3 > 0}, {"owner", "team-" + name}, {"endpoints", Json::list({host + "v1", host + "health"})}}));
		}
		return json(Json::object({{"version", "2.0.0"}, {"services", list}}));
	}

	// Three pages of 15, 15 and 12 items.
	webReply items(const webRequest& request) {
		constexpr int LAST_PAGE = 3;
		int page = 1;
		const auto asked = regex::first("~page=(\\d+)~", request.query);
		if(asked) page = static_cast<int>(text::toInteger((*asked)[1]));
		int held = 15;
		if(page == LAST_PAGE) held = 12;
		Json data = Json::list();
		for(int index = 1; index <= held; index++) data.push(Json::object({{"id", page * 100 + index}}));
		webReply reply = json(Json::object({{"page", page}, {"tags", Json::list({"a", "b"})}, {"data", data}}));
		if(page < LAST_PAGE) {
			reply.headers.emplace_back("Link", "</items?page=" + std::to_string(page + 1)
				+ R"(>; rel="next", </items?page=3>; rel="last")");
		}
		return reply;
	}

	webReply linkingTo(const std::string& next) {
		return {.headers = {{"Link", "<" + next + R"(>; rel="next")"}}, .body = "[]"};
	}

	webReply seenHeaders(const webRequest& request) {
		return json(Json::list({sentOr(request, "Authorization", "no login") + ", "
			+ sentOr(request, "Cookie", "no cookie") + ", " + sentOr(request, "X-Test", "no test")}));
	}

	webReply slow(const webRequest&) {
		wallClock::sleep(SLOW_SECONDS);
		return {.body = "late"};
	}

	const std::map<std::string, pageMaker>& pages() {
		static const std::map<std::string, pageMaker> PAGES = {
			{"/json", namesTools},
			{"/page", largePage},
			{"/services", services},
			{"/items", items},
			{"/old", [](const webRequest&) { return redirect("/json"); }},
			{"/elsewhere", [](const webRequest& request) { return redirect(localhost(request) + "/seen"); }},
			{"/nearby", [](const webRequest&) { return redirect("/seen"); }},
			{"/listed-elsewhere", [](const webRequest& request) { return linkingTo(localhost(request) + "/seen"); }},
			{"/listed-nearby", [](const webRequest&) { return linkingTo("/seen"); }},
			{"/seen", seenHeaders},
			{"/loop", [](const webRequest&) { return redirect("/loop"); }},
			{"/tohost", [](const webRequest& request) {
				return redirect("http://example.test:" + std::to_string(request.port) + "/host", 301);
			}},
			{"/host", [](const webRequest& request) { return plainText("host=" + request.header("Host")); }},
			{"/echo", [](const webRequest& request) {
				return plainText(request.method + " " + request.body + " " + request.header("X-Test"));
			}},
			{"/binary", [](const webRequest&) -> webReply {
				return {.headers = {{"Content-Type", "application/octet-stream"}}, .body = std::string("\0\x01\x02\xff", 4)};
			}},
			{"/slow", slow},
		};
		return PAGES;
	}
}

fakeServer httpSite::start(const std::string& secretFile) {
	return fakeServer::web([secretFile](const webRequest& request) -> webReply {
		const auto page = pages().find(request.path);
		webReply reply;
		if(page != pages().end()) {
			reply = page->second(request);
		} else if(request.path == "/tofile") {
			reply = redirect("file://" + secretFile);
		} else {
			reply = {.status = 404, .headers = {{"Content-Type", PLAIN_TEXT}}, .body = "not here"};
		}
		// As a PHP site sends them, for what ft leaves out of its answer and what it keeps.
		const std::string now = wallClock::format("D, d M Y H:i:s", wallClock::now(), "UTC") + " GMT";
		reply.headers.insert(reply.headers.begin(), {{"Date", now}, {"X-Powered-By", "PHP/8.5.0"}});
		return reply;
	});
}
