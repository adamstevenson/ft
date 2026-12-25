// Ports of this machine: UDP told from TCP, and a closed one told as such.
#include "fakeServers.h"
#include "testCase.h"

#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

namespace {
	// Sends every datagram back, once it has told its port. The socket is the program's alone, so that it is the one
	// ft finds as its holder.
	int echoDatagrams() {
		const loopbackSocket socket({.isUdp = true});
		::dprintf(STDOUT_FILENO, "%d\n", socket.port());
		while(true) {
			char bytes[2048];
			struct sockaddr_storage peer = {};
			socklen_t peerLength = sizeof(peer);
			auto* address = reinterpret_cast<struct sockaddr*>(&peer);
			const ssize_t received = ::recvfrom(socket.descriptor(), bytes, sizeof(bytes), 0, address, &peerLength);
			if(received < 0) return 1;
			::sendto(socket.descriptor(), bytes, static_cast<std::size_t>(received), 0, address, peerLength);
		}
	}

	void datagrams(testCase& test) {
		startedProgram echo(echoDatagrams, {.isSpokenTo = true});
		const std::string port = echo.line().value_or("");
		const std::string place = "127.0.0.1:" + port;
		const programAnswer replied = test.ft({"reach", "--udp", "--payload", "hello", place});
		test.check("reach udp sends the payload and reports the reply bytes", replied.exit == 0
			&& text::startsWith(replied.output, "udp " + place + " replied in ") && replied.says("with 5B: \"hello\""),
			replied.all());
		const programAnswer refused = test.ft({"reach", place});
		test.check("reach over TCP to a port only a UDP socket holds says so and names the holder", refused.exit == 2
			&& refused.says("refused the connection; but a UDP socket holds port " + port)
			&& refused.says("pid " + echo.pidText()) && refused.says("try udp=true"), refused.all());
		echo.stop();
		const programAnswer silent = test.ft({"reach", "--udp", "--timeout", "1", place});
		test.check("reach udp to a port nothing holds reports the refusal, not a reply", silent.exit == 2
			&& text::startsWith(silent.output, "no reply from udp 127.0.0.1"), silent.all());
	}

	void closedPort(testCase& test) {
		const std::string port = std::to_string(loopbackSocket::unusedPort());
		const programAnswer answer = test.ft({"port", port});
		test.check("port with nothing listening says so and names the ft_reach call that tests a connection", answer.exit == 2
			&& text::startsWith(answer.output, "port " + port + ": nothing listening; ft_reach target=\"127.0.0.1:" + port
				+ "\" tests a connection"), answer.all());
	}

	const testGroup GROUP("defects", {{"datagrams", datagrams}, {"a closed port", closedPort}});
}
