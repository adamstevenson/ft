#pragma once
#include "text.h"

#include <string>
#include <utility>
#include <vector>

struct httpRequest {
	std::string method = "GET";
	std::string url;
	// "Name: value" each.
	Strings headers;
	std::string data;
	// The name asked for at the url's own address, '' for the url's.
	std::string host;
	// Where to begin when the server chose the place, as with a next page; '' for the url. It is trusted no more than a
	// redirect from the url would be.
	std::string start;
	double timeout = 0;
	bool follow = true;
};

// Milliseconds from the start of the request; tls is 0 without TLS.
struct httpTiming {
	long long dns = 0;
	long long connect = 0;
	long long tls = 0;
	long long firstByte = 0;
	long long total = 0;
};

struct httpResponse {
	std::string url;
	int status = 0;
	std::string reason;
	// Names lower-case, in arrival order.
	std::vector<std::pair<std::string, std::string>> headers;
	std::string body;
	// The Content-Encoding the body is still in, as ft reads it not; '' for a body unpacked or sent plain.
	std::string unreadEncoding;
	httpTiming timing;
	// Why it broke off after its status, so that headers or the end of the body are missing; '' for a whole answer.
	std::string cut;
	// Where it redirects to, '' when it does not.
	std::string next;
	// An https answer whose certificate was not checked.
	bool unverified = false;
	std::string address;
	int port = 0;
	// The epoch second, 0 for plain http and for a certificate that was not checked.
	long long certificateExpires = 0;
};

struct httpExchange {
	// One response per request made, the last one final.
	std::vector<httpResponse> hops;
	// '' when a response came, else why not, and the url that failed.
	std::string failure;
	std::string failedUrl;
	// Still redirecting at the limit.
	bool redirectsCut = false;
};

// HTTP through libcurl (src/full/httpClient.cpp).
class httpClient {
public:
	static const Strings WRITE_METHODS;

	static httpExchange send(const httpRequest& request);
	// The url a page's link leads to, without its #fragment. One within the page's origin keeps the login of the page's
	// url, as the caller's login headers go there too.
	static std::string linkedUrl(const std::string& link, const std::string& pageUrl);
};
