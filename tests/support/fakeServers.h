#pragma once
#include "startedProgram.h"
#include "text.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct socketOptions {
	bool isUdp = false;
	// Without it a TCP socket has its port and no connection is taken.
	bool listens = true;
	// SO_REUSEPORT, for two sockets on one port.
	bool sharesPort = false;
	// 0 for any that is free.
	int port = 0;
	std::string address = "127.0.0.1";
	int backlog = 128;
};

// A socket of this machine, closed with this object.
class loopbackSocket {
public:
	// Fails when it cannot be had, as on a port in use.
	explicit loopbackSocket(const socketOptions& options = {});
	loopbackSocket(loopbackSocket&& other) noexcept;
	loopbackSocket& operator=(loopbackSocket&&) = delete;
	~loopbackSocket();

	int descriptor() const { return own; }
	int port() const { return ownPort; }
	std::string portText() const { return std::to_string(ownPort); }
	// "127.0.0.1:8080"
	std::string place() const;
	void close();

	// One that nothing listens on now.
	static int unusedPort();

private:
	int own = -1;
	int ownPort = 0;
	std::string address;
};

// The server's end of a connection, plain or TLS.
class servedConnection {
public:
	virtual ~servedConnection() = default;
	virtual void write(std::string_view bytes) = 0;
	// Up to so many bytes, '' at the end.
	virtual std::string read(std::size_t most) = 0;
};

struct webRequest {
	std::string method;
	// "/a?b=1", and its two parts.
	std::string target;
	std::string path;
	std::string query;
	// By their names in lower case.
	std::map<std::string, std::string> headers;
	std::string body;
	// The server's, for one handler that answers for several.
	int port = 0;

	// '' for a header that was not sent.
	std::string header(const std::string& name) const;
};

struct webReply {
	int status = 200;
	std::vector<std::pair<std::string, std::string>> headers = {};
	std::string body = "";
};

// A server on 127.0.0.1 that takes connections from the moment it is made, and stops with this object. Each connection
// is served in a process of its own: what a handler is to remember goes through a file.
class fakeServer {
public:
	using connectionHandler = std::function<void(servedConnection&)>;
	using webHandler = std::function<webReply(const webRequest&)>;

	// With the path of a PEM file (certificate, its chain, key) it speaks TLS.
	explicit fakeServer(const connectionHandler& handler, const std::string& pemPath = "", int port = 0);
	// Answers HTTP/1.1, with a Content-Length unless the reply gives one, and closes the connection.
	static fakeServer web(const webHandler& handler, const std::string& pemPath = "", int port = 0);
	// Serves the files of a folder, index.html for a folder's own path and 404 for what is not there.
	static fakeServer ofFolder(const std::string& folder);

	int port() const { return ownPort; }
	std::string portText() const { return std::to_string(ownPort); }
	// "http://127.0.0.1:8080", or https.
	std::string url() const;
	startedProgram& program() { return server; }

private:
	int ownPort;
	bool isTls;
	startedProgram server;

	fakeServer(loopbackSocket socket, const connectionHandler& handler, const std::string& pemPath);
};

// A DNS server on 127.0.0.1. It answers for ft.test (A, AAAA, MX, TXT, NS), its alias www.ft.test, empty.ft.test (a
// name with no records), noaddress.ft.test (an NS record and no address) and the reverse name of 127.0.0.7, and says
// NXDOMAIN for anything else.
class fakeDnsServer {
public:
	fakeDnsServer();
	// Answers a query, given and returned as the bytes of a message; '' for no answer.
	explicit fakeDnsServer(const std::function<std::string(const std::string&)>& answer);

	int port() const { return ownPort; }
	std::string place() const { return "127.0.0.1:" + std::to_string(ownPort); }

	// For a handler of a test's own: "a.b" as a message holds it, one record, the name and type a query asks for, and
	// the reply to it with these records. The code is 3 for NXDOMAIN, 0 for none.
	static std::string encodedName(const std::string& name);
	static std::string record(const std::string& name, int type, const std::string& data);
	static std::pair<std::string, int> askedIn(const std::string& query);
	static std::string replyTo(const std::string& query, const Strings& records, int code = 0);

private:
	int ownPort;
	startedProgram server;

	fakeDnsServer(loopbackSocket socket, const std::function<std::string(const std::string&)>& answer);
};
