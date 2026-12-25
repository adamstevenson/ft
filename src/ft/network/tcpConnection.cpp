#include "tcpConnection.h"

#include "json.h"
#include "process.h"
#include "text.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>

namespace {
	constexpr std::size_t MOST_REPLY_BYTES = 65535;
	constexpr std::size_t SHOWN_REPLY_BYTES = 200;
	constexpr Json::Style READABLE = {.bareSlashes = true, .bareUnicode = true, .replacesInvalid = true};

	struct releaseAddresses {
		void operator()(addrinfo* addresses) const { ::freeaddrinfo(addresses); }
	};

	using socketAddresses = std::unique_ptr<addrinfo, releaseAddresses>;

	// Every address of the host, for sockets of one kind; none when it does not resolve.
	socketAddresses addressesOf(const std::string& host, int port, int kind) {
		addrinfo wanted = {};
		wanted.ai_socktype = kind;
		addrinfo* found = nullptr;
		if(::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &wanted, &found) != 0) return nullptr;
		return socketAddresses(found);
	}

	int countOf(const socketAddresses& addresses) {
		int count = 0;
		for(const addrinfo* address = addresses.get(); address != nullptr; address = address->ai_next) count++;
		return count;
	}

	// A socket whose calls return at once, so a silent host cannot hold them past the deadline.
	openSocket socketFor(const addrinfo& address) {
		openSocket made(::socket(address.ai_family, address.ai_socktype, address.ai_protocol));
		if(!made.isOpen()) return made;
		process::keepToSelf(made.descriptor());
		if(::fcntl(made.descriptor(), F_SETFL, O_NONBLOCK) != 0) return openSocket(-1);
		return made;
	}

	// Whether the socket is ready for the events before the time is up.
	bool isReady(int socket, short events, double deadline) {
		while(true) {
			pollfd waiting = {socket, events, 0};
			const double left = std::max(0.0, deadline - wallClock::preciseNow());
			const int ready = ::poll(&waiting, 1, static_cast<int>(left * 1000) + 1);
			if(ready >= 0 || errno != EINTR) return ready > 0;
		}
	}

	// 0 once connected, else the errno that says why not.
	int connectBefore(int socket, const addrinfo& address, double deadline) {
		if(::connect(socket, address.ai_addr, address.ai_addrlen) == 0) return 0;
		if(errno != EINPROGRESS) return errno;
		if(!isReady(socket, POLLOUT, deadline)) return ETIMEDOUT;
		int problem = 0;
		socklen_t size = sizeof(problem);
		if(::getsockopt(socket, SOL_SOCKET, SO_ERROR, &problem, &size) != 0) return errno;
		return problem;
	}

	networkAttempt failedAttempt(int problem, int timeoutSeconds, long long milliseconds) {
		if(problem == ECONNREFUSED) return {"refused", "refused the connection", milliseconds, {}};
		if(problem == ETIMEDOUT) {
			return {"timed-out", "timed out after " + std::to_string(timeoutSeconds) + "s", milliseconds, {}};
		}
		if(problem == EHOSTUNREACH) return {"no-route", "is unreachable: no route to host", milliseconds, {}};
		if(problem == ENETUNREACH) return {"unreachable", "is unreachable: no route to its network", milliseconds, {}};
		return {"failed", std::string("could not be reached: ") + std::strerror(problem), milliseconds, {}};
	}

	networkAttempt unsent(const std::string& reason, double started) {
		return {"failed", "could not send: " + reason, duration::millisecondsSince(started), {}};
	}
}

networkAttempt tcpConnection::open(const std::string& host, int port, int timeoutSeconds) {
	const double started = wallClock::preciseNow();
	const socketAddresses addresses = addressesOf(host, port, SOCK_STREAM);
	if(!addresses) return {"unresolved", "does not resolve", duration::millisecondsSince(started), {}};
	int problem = 0;
	int untried = countOf(addresses);
	for(const addrinfo* address = addresses.get(); address != nullptr; address = address->ai_next) {
		const double now = wallClock::preciseNow();
		// A silent address leaves the others their share of the time.
		const double deadline = now + (started + timeoutSeconds - now) / untried--;
		openSocket socket = socketFor(*address);
		problem = errno;
		if(!socket.isOpen()) continue;
		problem = connectBefore(socket.descriptor(), *address, deadline);
		if(problem != 0) continue;
		const long long milliseconds = duration::millisecondsSince(started);
		return {"connected", "connected in " + std::to_string(milliseconds) + " ms", milliseconds, std::move(socket)};
	}
	return failedAttempt(problem, timeoutSeconds, duration::millisecondsSince(started));
}

networkAttempt udpExchange::with(const std::string& host, int port, const std::string& payload, int timeoutSeconds) {
	const double started = wallClock::preciseNow();
	const socketAddresses address = addressesOf(host, port, SOCK_DGRAM);
	if(!address) return unsent("the host does not resolve", started);
	const openSocket socket = socketFor(*address);
	if(!socket.isOpen()) return unsent(std::strerror(errno), started);
	if(::connect(socket.descriptor(), address->ai_addr, address->ai_addrlen) != 0) {
		return unsent(std::strerror(errno), started);
	}
	if(::send(socket.descriptor(), payload.data(), payload.size(), 0) < 0) return unsent(std::strerror(errno), started);
	if(!isReady(socket.descriptor(), POLLIN, wallClock::preciseNow() + timeoutSeconds)) {
		return {"no-reply", "sent " + byteSize::label(static_cast<long long>(payload.size())) + ", no reply within "
			+ std::to_string(timeoutSeconds)
			+ "s (UDP has no handshake: a silent service and a lost datagram look alike)",
			duration::millisecondsSince(started), {}};
	}
	std::string reply(MOST_REPLY_BYTES, '\0');
	const ssize_t received = ::recv(socket.descriptor(), reply.data(), reply.size(), 0);
	const int problem = errno;
	const long long milliseconds = duration::millisecondsSince(started);
	if(received < 0 && problem != ECONNREFUSED) {
		return {"failed", std::string("could not be heard: ") + std::strerror(problem), milliseconds, {}};
	}
	if(received < 0) {
		return {"refused", "refused: nothing is bound to that UDP port (ICMP port unreachable)", milliseconds, {}};
	}
	reply.resize(std::min(static_cast<std::size_t>(received), SHOWN_REPLY_BYTES));
	const std::string shown = Json(reply).encoded(READABLE).value_or("");
	return {"replied",
		"replied in " + std::to_string(milliseconds) + " ms with " + byteSize::label(received) + ": " + shown,
		milliseconds, {}};
}

bool localAddresses::holds(const std::string& address) {
	if(address == "0.0.0.0" || address == "::") return false;
	if(text::startsWith(address, "127.") || address == "::1") return true;
	const socketAddresses own = addressesOf(address, 0, SOCK_DGRAM);
	if(!own) return false;
	const openSocket socket = socketFor(*own);
	return ::bind(socket.descriptor(), own->ai_addr, own->ai_addrlen) == 0;
}
