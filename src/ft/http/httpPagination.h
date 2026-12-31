#pragma once
#include "httpReport.h"
#include "json.h"

#include <functional>
#include <string>
#include <vector>

// paginate=N: a JSON API's pages read along their Link: <...>; rel="next" headers, up to N pages. The array that
// pages is the body itself or, in an object, its longest array member on the first page that has an item; each page's
// items are counted, then all of them are shown joined.
class httpPagination {
public:
	static constexpr int MAX_PAGES = 100;

	using sender = std::function<httpExchange(const httpRequest&)>;

	// A test gives a sender of its own, which needs no server.
	httpPagination(httpRequest request, const httpDisplay& display, sender send = httpClient::send)
		: request(std::move(request)), display(display), send(std::move(send)) {}

	// Reads up to so many pages and writes them; the exit code.
	int read(std::size_t most);

private:
	struct page {
		std::string url;
		std::string status;
		Json::List items;
		// Why it ends the chain, '' when it does not.
		std::string problem;
		// The url its body names as the next page, '' for none.
		std::string nextInBody;
	};

	httpRequest request;
	httpDisplay display;
	sender send;
	// The member of a page's object that holds the items, or '' when the body is the array. It is settled once a page
	// has given an item, as an empty array does not tell which member pages.
	std::string member;
	bool isMemberSettled = false;

	page readPage(const httpReport& report);
	void chooseMember(const Json& body);
	// ": " and the start of an error's text on one line; '' for HTML, for binary data and when no body is asked for.
	std::string reasonIn(const httpReport& report) const;
	// The url under next or next_url, resolved as a Link header's is.
	static std::string nextNamedIn(const Json& body, const std::string& pageUrl);
	static std::string longestArrayMember(const Json& object);
	void write(const std::vector<page>& pages) const;
	void writeItems(Json::List items) const;
	// The url a Link header marks rel="next", resolved against the page's own url; '' when there is none.
	static std::string nextLink(const std::string& header, const std::string& pageUrl);
};
