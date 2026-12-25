#pragma once
#include "openSocket.h"

#include <string>

// What trying one address came to.
struct networkAttempt {
	// One word, for data: connected, refused, timed-out, no-route, unreachable, unresolved, failed; for UDP
	// replied, refused, no-reply, failed.
	std::string outcome;
	// Follows the address in a sentence: "refused the connection".
	std::string text;
	long long milliseconds = 0;
	// Open only when a TCP connection was made.
	openSocket socket;

	// Whether it got through.
	bool succeeded() const { return outcome == "connected" || outcome == "replied"; }
};

// A TCP connection to one address or name, timed, with what happened in words when it could not be made.
class tcpConnection {
public:
	static networkAttempt open(const std::string& host, int port, int timeoutSeconds);
};

// One UDP exchange with one address: a datagram sent on a connected socket, then a reply, an ICMP refusal, or
// silence until the timeout. UDP has no handshake, so silence proves nothing either way.
class udpExchange {
public:
	static networkAttempt with(const std::string& host, int port, const std::string& payload, int timeoutSeconds);
};

// Whether an address is this machine's: loopback, or one a socket here can be bound to, which the kernel allows
// only for an address of its own interfaces and for the wildcards, which are nobody's.
class localAddresses {
public:
	static bool holds(const std::string& address);
};
