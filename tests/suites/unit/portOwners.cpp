// ft port: what listens on a port, and which processes hold it.
#include "answerWords.h"
#include "fakeServers.h"
#include "portHolders.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"
#include "wallClock.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <optional>
#include <sys/socket.h>
#include <unistd.h>

namespace {
	using namespace answerWords;

	// "pid 123", of this test.
	std::string ownPid() {
		return "pid " + std::to_string(::getpid());
	}

	// A process of its own that holds such a socket. Without its line "ready" it could not be had.
	startedProgram holderOf(const socketOptions& options, const std::function<void()>& closeInherited) {
		return startedProgram([&]() {
			closeInherited();
			const loopbackSocket held(options);
			if(::write(STDOUT_FILENO, "ready\n", 6) < 0) return 1;
			wallClock::sleep(60);
			return 0;
		}, {.isSpokenTo = true});
	}

	sockaddr_in placeOf(const std::string& address, int port) {
		sockaddr_in place = {};
		place.sin_family = AF_INET;
		place.sin_port = htons(static_cast<uint16_t>(port));
		::inet_pton(AF_INET, address.c_str(), &place.sin_addr);
		return place;
	}

	// A connection to the port from an own address and port, 0 for any port.
	int connectedTo(int port, const std::string& ownAddress = "127.0.0.1", int ownPort = 0) {
		const sockaddr_in server = placeOf("127.0.0.1", port);
		const sockaddr_in own = placeOf(ownAddress, ownPort);
		const int connection = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
		if(connection < 0) return -1;
		if(::bind(connection, reinterpret_cast<const sockaddr*>(&own), sizeof(own)) == 0
			&& ::connect(connection, reinterpret_cast<const sockaddr*>(&server), sizeof(server)) == 0) return connection;
		::close(connection);
		return -1;
	}

	void onePort(testCase& test) {
		const loopbackSocket server;
		const std::string port = server.portText();
		const programAnswer one = test.ft({"port", "--port", port});
		test.check("port answers one port with its address, protocol and owner", one.exit == 0
			&& one.says("port " + port + ": listening on 127.0.0.1 (tcp), " + ownPid() + " "), one.all());
		const programAnswer every = test.ft({"port"});
		test.check("port with no arguments lists every listening socket with its owner", every.exit == 0
			&& regex::matches("~^tcp\\s+127\\.0\\.0\\.1:" + port + "\\s+" + std::to_string(::getpid()) + "\\s~m", every.output),
			every.all());
		const int client = connectedTo(server.port());
		if(client < 0) test.stop("no connection to the test's own port");
		const int accepted = ::accept4(server.descriptor(), nullptr, nullptr, SOCK_CLOEXEC);
		if(accepted < 0) test.stop("the test's own port takes no connection");
		const programAnswer connected = test.ft({"port", "--connections", "--port", port});
		test.check("port --connections counts the established connections", connected.says("1 established connection"),
			connected.all());
		::close(client);
		::close(accepted);

		const loopbackSocket udp({.isUdp = true});
		const programAnswer datagrams = test.ft({"port", "--port", udp.portText()});
		test.check("port reports a bound UDP socket", datagrams.exit == 0 && datagrams.says("listening on 127.0.0.1 (udp)"),
			datagrams.all());
		const programAnswer noPort = test.ft({"port", "--port", "0", ""});
		test.check("port 0 or empty names no port, so every one is listed", noPort.exit == 0
			&& regex::matches("~^\\d+ listening sockets? on \\d+ ports?\\b~", noPort.output), noPort.all());
	}

	// A program's own end of a connection may have the port number of a server on another address.
	void connectionOfAnother(testCase& test) {
		const loopbackSocket server;
		const loopbackSocket elsewhere;
		const int client = connectedTo(elsewhere.port(), "127.0.0.2", server.port());
		if(client < 0) test.stop("no connection from the server's port number on another address");
		const programAnswer answer = test.ft({"port", "--connections", "--port", server.portText()});
		test.check("port --connections leaves out a connection of another address",
			answer.says("0 established connections"), answer.all());
		::close(client);
	}

	// The silent ports are bound by the test, so that no other process can listen on them meanwhile.
	void severalPorts(testCase& test) {
		const loopbackSocket silent({.listens = false});
		const loopbackSocket alsoSilent({.listens = false});
		const std::string port = silent.portText();
		const programAnswer nothing = test.ft({"port", "--port", port});
		test.check("port exits 2 with a sentence when nothing listens", nothing.exit == 2
			&& nothing.says("port " + port + ": nothing listening"), nothing.all());
		const loopbackSocket server;
		const programAnswer both = test.ft({"port", server.portText(), port});
		test.check("port answers several ports in one call, a sentence each, after a verdict over them", both.exit == 0
			&& text::startsWith(both.output, "2 ports: " + server.portText() + " listening, " + port + " nothing listening")
			&& hasAll(both.output, {"\nport " + server.portText() + ": listening on 127.0.0.1 (tcp), " + ownPid(),
				"\nport " + port + ": nothing listening"}), both.all());
		const programAnswer none = test.ft({"port", alsoSilent.portText(), port});
		const std::string sentence = text::trim(none.output);
		test.check("port of several ports with nothing listening on any is one sentence, exit 2", none.exit == 2
			&& text::startsWith(sentence, "nothing listening on any of 2 ports: " + alsoSilent.portText() + ", " + port
			+ "; ft_reach targets=") && !text::contains(sentence, "\n"), none.all());
	}

	void sharedPort(testCase& test) {
		loopbackSocket first({.sharesPort = true});
		const std::string port = first.portText();
		loopbackSocket second({.sharesPort = true, .port = first.port()});
		const programAnswer own = test.ft({"port", "--port", port});
		test.check("port says when one process holds several sockets on a port",
			own.says("2 sockets") && !own.says("co-bound"), own.all());

		startedProgram rival = holderOf({.sharesPort = true, .port = first.port()}, [&]() {
			first.close();
			second.close();
		});
		rival.line();
		const programAnswer shared = test.ft({"port", "--port", port});
		test.check("port calls out two processes co-bound to one port", hasAll(shared.output,
			{"co-bound by 2 processes", "pid " + rival.pidText(), ownPid()}), shared.all());
		const programAnswer every = test.ft({"port"});
		test.check("port with no arguments flags the co-bound port",
			regex::matches("~^note: port " + port + ": .*co-bound by 2 processes~m", every.output), every.all());
	}

	void sharedUdpPort(testCase& test) {
		loopbackSocket first({.isUdp = true, .sharesPort = true});
		startedProgram rival = holderOf({.isUdp = true, .sharesPort = true, .port = first.port()}, [&]() { first.close(); });
		rival.line();
		const programAnswer answer = test.ft({"port", first.portText()});
		test.check("port tells UDP sockets bound beside each other apart from shared TCP connections",
			answer.says("co-bound by 2 processes with separate UDP sockets")
			&& !answer.says("connections between them"), answer.all());
	}

	// /proc gives the pids in the order of their digits, so a worker may stand before the server that started it.
	void inheritedSocket(testCase& test) {
		const startedProgram worker = startedProgram::sleeper({"ft-port-worker"});
		const long long server = ::getpid();
		test.same("a socket belongs to the process that started the others that have it",
			portHolders::holderAmong({worker.pid(), server}), server);
		test.same("also when that one is listed first", portHolders::holderAmong({server, worker.pid()}), server);
	}

	// Two processes on one port number share nothing when the protocol or the address differs.
	void checkApart(testCase& test, const std::string& protocol, const socketOptions& options, int triesLeft = 5) {
		loopbackSocket own;
		socketOptions beside = options;
		beside.port = own.port();
		startedProgram other = holderOf(beside, [&]() { own.close(); });
		// Any other program may have that number there already.
		if(other.line() != "ready") {
			if(triesLeft == 0) test.stop("no port number that is free for both");
			checkApart(test, protocol, options, triesLeft - 1);
			return;
		}
		const programAnswer answer = test.ft({"port", own.portText()});
		test.check("port does not call a process on " + protocol + "://" + beside.address + ":" + own.portText()
			+ " beside one on tcp://127.0.0.1 co-bound",
			answer.says("pid " + other.pidText()) && !answer.says("co-bound"), answer.all());
	}

	void portsApart(testCase& test) {
		checkApart(test, "udp", {.isUdp = true});
		checkApart(test, "tcp", {.address = "127.0.0.2"});
	}

	const testGroup GROUP("unit", {{"port", onePort}, {"port and another's connection", connectionOfAnother},
		{"port of several ports", severalPorts},
		{"port held twice", sharedPort}, {"port held twice by UDP", sharedUdpPort}, {"port held apart", portsApart},
		{"holder of an inherited socket", inheritedSocket}});
}
