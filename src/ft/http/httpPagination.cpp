#include "httpPagination.h"

#include "exactNumbers.h"
#include "fail.h"
#include "ftReport.h"
#include "jsonLayout.h"
#include "regex.h"
#include "wording.h"

#include <unordered_set>

namespace {
	// A url and its parameters, whose quoted values may hold commas and semicolons.
	const std::string LINK = "~<([^>]*)>\\s*((?:;(?:\"[^\"]*\"|[^,;\"])*)*)~";
	const std::string REL = "~;\\s*rel\\s*=\\s*\"?([^\";]*)~i";
	const std::string SPACES = "~\\s+~";
	const Strings HTML_TYPES = {"text/html", "application/xhtml+xml"};
	const std::string HTML_START = "~^\\s*<(?:!doctype\\s+html|html)\\b~i";
	// A whole url, or a path or a query of the page's site; a cursor or a page number is none.
	const std::string URL_START = "~^(?:https?://|[/?])~i";
	constexpr std::size_t REASON_BYTES = 200;

	std::string itemCount(std::size_t count) {
		return quantity::of(count, "item", "items");
	}
}

int httpPagination::read(std::size_t most) {
	std::vector<page> pages;
	httpRequest call = request;
	std::string stopped;
	bool isUnverified = false;
	std::unordered_set<std::string> urlsRead;
	bool hasNext = true;
	while(hasNext && stopped.empty() && pages.size() < most) {
		httpExchange exchange = send(call);
		if(!exchange.failure.empty()) {
			if(pages.empty()) return ftReport::noResult(httpReport::failureSentence(call, exchange));
			stopped = "page " + std::to_string(pages.size() + 1) + " got no response: " + exchange.failure;
			break;
		}
		const httpReport report(call, std::move(exchange), display);
		isUnverified = isUnverified || report.wasUnverified();
		if(urlsRead.contains(report.finalUrl())) {
			stopped = "page " + std::to_string(pages.size()) + " links to " + call.start + ", which redirects to "
				+ report.finalUrl() + ", which was read already";
			break;
		}
		pages.push_back(readPage(report));
		urlsRead.insert({report.url(), report.finalUrl()});
		if(!call.start.empty()) urlsRead.insert(call.start);
		stopped = pages.back().problem;
		call.start = nextLink(report.joinedHeader("link"), report.finalUrl());
		hasNext = !call.start.empty();
		if(stopped.empty() && urlsRead.contains(call.start)) {
			stopped = "page " + std::to_string(pages.size()) + " links to " + call.start + ", which was read already";
		}
	}
	write(pages);
	if(isUnverified) httpReport::noteUnverified(request.host);
	if(!stopped.empty()) {
		ftReport::note("the pages stop early: " + stopped);
	} else if(hasNext) {
		std::string more = ", so raise paginate (at most " + std::to_string(MAX_PAGES) + ") for more";
		if(most == MAX_PAGES) more = ", which url= reads on from";
		ftReport::note("stopped at paginate=" + std::to_string(most) + " pages; the last one links to "
			+ call.start + more);
	} else if(const std::string& next = pages.back().nextInBody; !next.empty() && !urlsRead.contains(next)) {
		ftReport::note("page " + std::to_string(pages.size()) + " names " + next
			+ " as its next page in the body, and only Link rel=next is followed; url= reads on from there");
	}
	return FT_OK;
}

httpPagination::page httpPagination::readPage(const httpReport& report) {
	page page = {report.finalUrl(), report.statusText(), {}, "", ""};
	if(report.status() >= 300) {
		page.problem = "page answered " + page.status + reasonIn(report);
		return page;
	}
	if(!report.cut().empty()) {
		page.problem = page.url + " broke off: " + report.cut();
		return page;
	}
	const Json::Parsed body = exactNumbers::parsed(report.readableBody().text);
	if(!body.isValid()) {
		page.problem = page.url + " is not JSON (" + body.problem + ")";
		return page;
	}
	page.nextInBody = nextNamedIn(body.value, page.url);
	if(!isMemberSettled) chooseMember(body.value);
	if(member.empty()) {
		page.items = body.value.items();
	} else {
		page.items = body.value[member].items();
	}
	isMemberSettled = isMemberSettled || !page.items.empty();
	return page;
}

// A page that names no array leaves the member as it is.
void httpPagination::chooseMember(const Json& body) {
	if(body.isList()) {
		member = "";
		return;
	}
	const std::string longest = longestArrayMember(body);
	if(!longest.empty()) member = longest;
}

std::string httpPagination::reasonIn(const httpReport& report) const {
	if(report.status() < 400 || display.maxBody == 0 || text::isOneOf(report.mediaType(), HTML_TYPES)) return "";
	const std::string body = report.readableBody().text;
	if(!httpBodyView::isText(body) || regex::matches(HTML_START, body)) return "";
	const std::string line = text::trim(regex::replace(SPACES, " ", body));
	if(line.empty()) return "";
	return ": " + utf8Text::clipped(line, REASON_BYTES);
}

std::string httpPagination::nextNamedIn(const Json& body, const std::string& pageUrl) {
	if(!body.isObject()) return "";
	for(const std::string name : {"next", "next_url"}) {
		const std::string link = text::trim(body[name].textView());
		if(regex::matches(URL_START, link)) return httpClient::linkedUrl(link, pageUrl);
	}
	return "";
}

std::string httpPagination::longestArrayMember(const Json& object) {
	std::string longest;
	std::size_t length = 0;
	for(const auto& [name, value] : object.fields()) {
		if(!value.isList() || (!longest.empty() && value.size() <= length)) continue;
		longest = name;
		length = value.size();
	}
	return longest;
}

// "GET url → 3 pages, 42 items in data[*] (15 + 15 + 12), all 200 OK", a row per page, then the items of every
// page joined, clipped as a JSON body is.
void httpPagination::write(const std::vector<page>& pages) const {
	Strings counts;
	orderedMap<std::string, bool> statuses;
	Json::List items;
	for(const page& page : pages) {
		counts.push_back(std::to_string(page.items.size()));
		statuses[page.status] = true;
		items.insert(items.end(), page.items.begin(), page.items.end());
	}
	std::string where = "the body";
	if(!member.empty()) where = member + "[*]";
	std::string status = "answered " + text::join(", ", statuses.keys());
	if(statuses.size() == 1) status = "all " + statuses.front().first;
	ftReport::verdict(request.method + " " + request.url + " → "
		+ quantity::of(pages.size(), "page", "pages") + ", "
		+ itemCount(items.size()) + " in " + where + " (" + text::join(" + ", counts) + "), " + status);
	std::size_t number = 0;
	for(const page& page : pages) {
		const std::string count = std::to_string(++number);
		const std::string held = itemCount(page.items.size());
		ftReport::row("page " + count + ": " + page.status + ", " + held + "  " + page.url + "\n",
			count + "\t" + page.url + "\t" + page.status + "\t" + std::to_string(page.items.size()) + "\n");
	}
	if(!items.empty() && display.maxJson > 0) writeItems(std::move(items));
}

void httpPagination::writeItems(Json::List items) const {
	const clippedText shown = jsonLayout::of(Json(std::move(items)), display.maxJson);
	ftReport::label("items of every page, joined:\n" + shown.kept + "\n");
	shown.noteLeft(" of items; max_body shows more");
}

std::string httpPagination::nextLink(const std::string& header, const std::string& pageUrl) {
	for(const regex::match& link : regex::all(LINK, header)) {
		const std::optional<regex::match> rel = regex::first(REL, link[2]);
		if(!rel) continue;
		if(text::isOneOf("next", regex::split(SPACES, text::lower(text::trim((*rel)[1]))))) {
			return httpClient::linkedUrl(text::trim(link[1]), pageUrl);
		}
	}
	return "";
}
