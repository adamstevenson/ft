#pragma once
#include "httpReport.h"
#include "json.h"

#include <string>
#include <vector>

// paginate=N: a JSON API's pages read along their Link: <...>; rel="next" headers, up to N pages. The array that
// pages is the body itself or, in an object, its longest array member on the first page; each page's items are
// counted, then all of them are shown joined.
class httpPagination {
public:
	static constexpr int MAX_PAGES = 100;

	httpPagination(httpRequest request, const httpDisplay& display) : request(std::move(request)), display(display) {}

	// Reads up to so many pages and writes them; the exit code.
	int read(std::size_t most);

private:
	struct page {
		std::string url;
		std::string status;
		Json::List items;
		// Why it ends the chain, '' when it does not.
		std::string problem;
	};

	httpRequest request;
	httpDisplay display;
	// The member of the first page's object that holds the items, or '' when the body is the array.
	std::string member;

	page readPage(const httpReport& report, bool isFirst);
	static std::string longestArrayMember(const Json& object);
	void write(const std::vector<page>& pages) const;
	void writeItems(Json::List items) const;
	// The url a Link header marks rel="next", resolved against the page's own url; '' when there is none.
	static std::string nextLink(const std::string& header, const std::string& pageUrl);
};
