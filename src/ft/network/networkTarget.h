#pragma once
#include <string>

// Where a network command connects: host:port, [v6]:port, a bare host or address with the port given apart, or
// an http(s) URL, whose scheme gives the default port and says TLS is spoken.
struct networkTarget {
	// Which port counts when the text names one and the flag another.
	enum class portChoice { flag, text };

	std::string host;
	// The default when none is given.
	int port = 0;
	// An https URL.
	bool tls = false;
	// Whether the text itself says the port; the one a URL's scheme stands for is not said.
	bool namesPort = false;

	static networkTarget parse(const std::string& given, const std::string& portFlag, int defaultPort,
		portChoice preferred = portChoice::flag);
	// "example.com:443", "[::1]:443".
	static std::string endpoint(const std::string& host, int port);
	// The same of a port as it was given, for parse() to check.
	static std::string endpoint(const std::string& host, const std::string& port);
	// "example.com" for "example.com.", which names the same host to a certificate.
	static std::string withoutFinalDot(const std::string& host);
	static bool isAddress(const std::string& host);
	// The 4 or 16 bytes of an address, '' for any other text.
	static std::string addressBytes(const std::string& host);
};
