#pragma once
#include "openSocket.h"

#include <string>
#include <vector>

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

// An address that did not take the connection, and the errno that says why.
struct addressFailure {
	std::string address;
	int problem = 0;
};

// A TCP connection to one address or name, timed, with what happened in words when it could not be made.
class tcpConnection {
public:
	// The timeout is for the connection alone and starts once the name is looked up.
	static networkAttempt open(const std::string& host, int port, int timeoutSeconds);
	// What a host comes to of which every address failed, one at least: their common problem, else each with its own.
	// The outcome is that of an address this machine has a way to, if there is one.
	static networkAttempt failed(std::vector<addressFailure> failures, int timeoutSeconds, long long milliseconds);
	// Why getaddrinfo gave no address, by its code, to follow the host: "does not resolve", or "could not be looked up:
	// ..." when nobody could say.
	static std::string lookupProblem(int code);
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
