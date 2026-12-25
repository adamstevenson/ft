#include "urlParts.h"

#include "regex.h"
#include "text.h"

#include <algorithm>

namespace {
	constexpr std::size_t MOST_PORT_DIGITS = 5;
	constexpr long long HIGHEST_PORT = 65535;
	constexpr int HTTP_PORT = 80;
	constexpr int HTTPS_PORT = 443;
	const std::string PARTS = "~^([a-z0-9+.-]+)://([^/?#]*)([^?#]*)(?:\\?([^#]*))?(?:#(.*))?$~is";
	const std::string WEB_ORIGIN = "~^https?://[^/?#]*~i";
	const std::string BARE_HOST = "~^(?:localhost|\\d{1,3}(?:\\.\\d{1,3}){3}|[a-z0-9][a-z0-9.-]*(?=:\\d))"
		"(?::\\d{1,5})?(?=[/?#]|$)~i";
	const std::string HEX_DIGITS = "0123456789ABCDEF";

	bool isPlain(char character) {
		const bool isLetter = (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z');
		const bool isDigit = character >= '0' && character <= '9';
		return isLetter || isDigit || character == '-' || character == '.' || character == '_' || character == '~';
	}

	bool isControl(char character) {
		const auto byte = static_cast<unsigned char>(character);
		return byte < 0x20 || byte == 0x7F;
	}
}

std::optional<urlParts> urlParts::of(std::string_view url) {
	std::string readable(url);
	std::replace_if(readable.begin(), readable.end(), isControl, '_');
	const std::optional<regex::match> found = regex::first(PARTS, readable);
	if(!found) return std::nullopt;
	urlParts parts;
	parts.scheme = (*found)[1];
	parts.host = (*found)[2];
	parts.path = (*found)[3];
	parts.query = (*found)[4];
	parts.fragment = (*found)[5];
	const std::size_t at = parts.host.rfind('@');
	if(at != text::npos) {
		const Strings login = text::split(":", parts.host.substr(0, at), 2);
		parts.user = login[0];
		if(login.size() == 2) parts.password = login[1];
		parts.host.erase(0, at + 1);
	}
	const std::size_t colon = parts.host.rfind(':');
	if(colon != text::npos && !text::endsWith(parts.host, "]")) {
		const std::string port = parts.host.substr(colon + 1);
		const long long number = text::toInteger(port);
		const bool isPort = text::isDigits(port) && port.size() <= MOST_PORT_DIGITS && number <= HIGHEST_PORT;
		if(!port.empty() && !isPort) return std::nullopt;
		if(isPort) parts.port = static_cast<int>(number);
		parts.host.erase(colon);
	}
	if(parts.host.empty()) return std::nullopt;
	return parts;
}

int urlParts::portOrDefault() const {
	if(port) return *port;
	if(text::lower(scheme) == "https") return HTTPS_PORT;
	return HTTP_PORT;
}

bool urlText::isWeb(std::string_view url) {
	return regex::matches(WEB_ORIGIN, url);
}

std::string urlText::withScheme(const std::string& url) {
	if(regex::matches(BARE_HOST, url)) return "http://" + url;
	return url;
}

std::string urlText::afterHost(std::string_view url) {
	return regex::replace(WEB_ORIGIN, "", url);
}

std::string urlText::lowerHost(std::string_view url) {
	return text::lower(urlParts::of(url).value_or(urlParts()).host);
}

std::string urlText::encoded(std::string_view bytes) {
	std::string encoded;
	encoded.reserve(bytes.size());
	for(const char character : bytes) {
		if(isPlain(character)) {
			encoded += character;
			continue;
		}
		const auto byte = static_cast<unsigned char>(character);
		encoded += '%';
		encoded += HEX_DIGITS[byte >> 4];
		encoded += HEX_DIGITS[byte & 0x0F];
	}
	return encoded;
}

std::string urlText::decoded(std::string_view text) {
	std::string decoded;
	const std::size_t size = text.size();
	for(std::size_t at = 0; at < size; at++) {
		const std::string_view digits = text.substr(std::min(at + 1, size), 2);
		if(text[at] == '%' && digits.size() == 2 && text::isHexDigits(digits)) {
			decoded += static_cast<char>(std::stoi(std::string(digits), nullptr, 16));
			at += 2;
		} else if(text[at] == '+') {
			decoded += ' ';
		} else {
			decoded += text[at];
		}
	}
	return decoded;
}
