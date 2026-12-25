#include "credentialHeaders.h"

#include "urlParts.h"

namespace {
	const Strings NAMES = {"authorization", "cookie", "proxy-authorization"};

	// "https://example.com:443", the default port filled in.
	std::string originOf(const std::string& url) {
		const urlParts parts = urlParts::of(url).value_or(urlParts());
		return text::lower(parts.scheme) + "://" + text::lower(parts.host) + ":"
			+ std::to_string(parts.portOrDefault());
	}

	std::string nameOf(const std::string& header) {
		return text::trim(header.substr(0, header.find(':')));
	}

	bool holdsCredential(const std::string& header) {
		return credentialHeaders::isCredential(nameOf(header));
	}
}

bool credentialHeaders::isCredential(const std::string& name) {
	return text::isOneOf(text::lower(name), NAMES);
}

bool credentialHeaders::isHost(const std::string& header) {
	return text::lower(nameOf(header)) == "host";
}

bool credentialHeaders::isSameOrigin(const std::string& first, const std::string& second) {
	return originOf(first) == originOf(second);
}

Strings credentialHeaders::sentTo(const std::string& url, const std::string& callersUrl, Strings headers) {
	if(!isSameOrigin(url, callersUrl)) std::erase_if(headers, holdsCredential);
	if(urlText::lowerHost(url) != urlText::lowerHost(callersUrl)) std::erase_if(headers, isHost);
	return headers;
}
