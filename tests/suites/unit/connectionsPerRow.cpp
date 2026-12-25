// ft port --connections: each connection counts for the one socket that took it.
#include "fakeServers.h"
#include "regex.h"
#include "testCase.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
	// Both ends of a connection to a server of this test.
	class ownConnection {
	public:
		explicit ownConnection(const loopbackSocket& server) {
			sockaddr_in place = {};
			place.sin_family = AF_INET;
			place.sin_port = htons(static_cast<uint16_t>(server.port()));
			::inet_pton(AF_INET, "127.0.0.1", &place.sin_addr);
			client = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
			if(::connect(client, reinterpret_cast<const sockaddr*>(&place), sizeof(place)) != 0) return;
			accepted = ::accept4(server.descriptor(), nullptr, nullptr, SOCK_CLOEXEC);
		}
		ownConnection(const ownConnection&) = delete;
		ownConnection& operator=(const ownConnection&) = delete;
		~ownConnection() {
			if(client >= 0) ::close(client);
			if(accepted >= 0) ::close(accepted);
		}

		bool isMade() const { return accepted >= 0; }

	private:
		int client = -1;
		int accepted = -1;
	};

	bool hasRow(const programAnswer& listed, const std::string& protocol, const std::string& place,
		const std::string& connections) {
		return regex::matches("~^" + protocol + "\\s+" + regex::quoted(place) + "\\s+" + std::to_string(::getpid())
			+ "\\s+1\\s+" + connections + "\\s~m", listed.output);
	}

	void ofOneProcess(testCase& test) {
		const loopbackSocket server;
		const loopbackSocket elsewhere({.port = server.port(), .address = "127.0.0.2"});
		const loopbackSocket datagrams({.isUdp = true, .port = server.port()});
		const ownConnection first(server);
		const ownConnection second(server);
		if(!first.isMade() || !second.isMade()) test.stop("no connection to the test's own port");
		const programAnswer listed = test.ft({"port", "--connections"});
		test.check("the address that took the connections counts them", hasRow(listed, "tcp", server.place(), "2"),
			listed.all());
		test.check("another address of the same process counts none", hasRow(listed, "tcp", elsewhere.place(), "0"),
			listed.all());
		test.check("a UDP socket has none to count", hasRow(listed, "udp", datagrams.place(), "-"), listed.all());
	}

	// The kernel gives a connection to the exact address before the one that takes every address.
	void besideEveryAddress(testCase& test) {
		const loopbackSocket everywhere({.sharesPort = true, .address = "0.0.0.0"});
		const loopbackSocket exact({.sharesPort = true, .port = everywhere.port()});
		const ownConnection connection(exact);
		if(!connection.isMade()) test.stop("no connection to the test's own port");
		const programAnswer listed = test.ft({"port", "--connections"});
		test.check("a connection counts for its exact address and not for 0.0.0.0 as well",
			hasRow(listed, "tcp", exact.place(), "1") && hasRow(listed, "tcp", everywhere.place(), "0"), listed.all());
	}

	void onEveryAddress(testCase& test) {
		const loopbackSocket everywhere({.address = "0.0.0.0"});
		const ownConnection connection(everywhere);
		if(!connection.isMade()) test.stop("no connection to the test's own port");
		const programAnswer listed = test.ft({"port", "--connections"});
		test.check("0.0.0.0 counts what came to any address", hasRow(listed, "tcp", everywhere.place(), "1"),
			listed.all());
	}

	const testGroup GROUP("unit", {{"connections of one process's sockets", ofOneProcess},
		{"connections beside every address", besideEveryAddress}, {"connections on every address", onEveryAddress}});
}
