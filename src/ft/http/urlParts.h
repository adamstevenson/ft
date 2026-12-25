#pragma once
#include <optional>
#include <string>
#include <string_view>

// "https://user:pass@example.com:8443/a/b?c=d#e" taken apart. A part the url does not have is ''.
struct urlParts {
	std::string scheme;
	std::string user;
	std::string password;
	// An IPv6 address keeps its brackets.
	std::string host;
	std::optional<int> port;
	std::string path;
	std::string query;
	std::string fragment;

	// Nothing for a text that is not scheme://host with a port up to 65535 if any.
	static std::optional<urlParts> of(std::string_view url);
	// The port it names, else that of https or http.
	int portOrDefault() const;
};

// What a url's text says, and percent-encoding.
namespace urlText {
	// Whether it is an http or https url.
	bool isWeb(std::string_view url);
	// The url with http:// before it when it is a host and no scheme: localhost, an IPv4 address or host:port, with or
	// without a path; any other text as it came.
	std::string withScheme(const std::string& url);
	// The part after the host of an http or https url: "/a/b?c=d#e"; any other text whole.
	std::string afterHost(std::string_view url);
	// Its host in lower case, '' for a text that is no url.
	std::string lowerHost(std::string_view url);

	// Every byte but letters, digits and -._~ as %XX.
	std::string encoded(std::string_view bytes);
	// %XX as its byte, and + as a space.
	std::string decoded(std::string_view text);
}
