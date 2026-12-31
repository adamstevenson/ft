#include "networkTarget.h"

#include "fail.h"
#include "regex.h"
#include "socketTable.h"
#include "text.h"
#include "urlParts.h"
#include "wording.h"

#include <arpa/inet.h>

namespace {
	const std::string BRACKETED = "~^\\[([^\\]]+)\\](?::(\\d*))?$~";

	int portFrom(const std::string& text, const std::string& name) {
		return static_cast<int>(positiveNumber::from(text, name, socketTable::HIGHEST_PORT));
	}

	networkTarget fromUrl(const std::string& url) {
		const std::optional<urlParts> parts = urlParts::of(url);
		if(!parts) fail("'" + url + "' is not a URL with a host");
		return {text::trim(parts->host, "[]"), parts->portOrDefault(), text::lower(parts->scheme) == "https",
			parts->port.value_or(0) != 0};
	}
}

networkTarget networkTarget::parse(const std::string& given, const std::string& portFlag, int defaultPort,
		portChoice preferred) {
	const std::string text = text::trim(given);
	networkTarget target = {text, 0, false, false};
	const std::optional<regex::match> bracketed = regex::first(BRACKETED, text);
	if(urlText::isWeb(text)) {
		target = fromUrl(text);
	} else if(bracketed) {
		target.host = (*bracketed)[1];
		target.namesPort = !(*bracketed)[2].empty();
		if(target.namesPort) target.port = portFrom((*bracketed)[2], "the port");
	} else if(text::countOf(text, ":") == 1) {
		const Strings parts = text::split(":", text);
		target.host = parts[0];
		target.port = portFrom(parts[1], "the port");
		target.namesPort = true;
	}
	if(!portFlag.empty()) {
		const int flagged = portFrom(portFlag, "--port");
		if(!target.namesPort || preferred == portChoice::flag) target.port = flagged;
	}
	if(target.port == 0) target.port = defaultPort;
	if(target.host.empty()) fail("'" + text + "' names no host");
	return target;
}

std::string networkTarget::endpoint(const std::string& host, int port) {
	return endpoint(host, std::to_string(port));
}

std::string networkTarget::endpoint(const std::string& host, const std::string& port) {
	if(text::contains(host, ":")) return "[" + host + "]:" + port;
	return host + ":" + port;
}

std::string networkTarget::withoutFinalDot(const std::string& host) {
	if(host.size() < 2 || !text::endsWith(host, ".")) return host;
	return host.substr(0, host.size() - 1);
}

bool networkTarget::isAddress(const std::string& host) {
	return !addressBytes(host).empty();
}

std::string networkTarget::addressBytes(const std::string& host) {
	std::string bytes(sizeof(in6_addr), '\0');
	if(::inet_pton(AF_INET6, host.c_str(), bytes.data()) == 1) return bytes;
	bytes.resize(sizeof(in_addr));
	if(::inet_pton(AF_INET, host.c_str(), bytes.data()) == 1) return bytes;
	return "";
}
