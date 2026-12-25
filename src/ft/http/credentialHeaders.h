#pragma once
#include "text.h"

#include <string>

// The caller's headers on the way to a url that a server chose: a redirect or the next page.
namespace credentialHeaders {
	// Without Authorization, Cookie and Proxy-Authorization when the url is of another origin than the one the caller
	// named, and without Host when it is of another host, as curl -L does.
	Strings sentTo(const std::string& url, const std::string& callersUrl, Strings headers);
	bool isCredential(const std::string& name);
	// Whether a "Name: value" is the Host header.
	bool isHost(const std::string& header);
	// Whether they agree in scheme, host and port.
	bool isSameOrigin(const std::string& first, const std::string& second);
}
