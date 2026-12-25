#include "fakeServers.h"

#include "fail.h"
#include "files.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <memory>
#include <netinet/in.h>
#include <openssl/ssl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
	constexpr std::size_t MESSAGE_BYTES = 65536;
	const std::string HEAD_END = "\r\n\r\n";

	class plainConnection : public servedConnection {
	public:
		explicit plainConnection(int descriptor) : descriptor(descriptor) {}

		void write(std::string_view bytes) override {
			while(!bytes.empty()) {
				const ssize_t written = ::send(descriptor, bytes.data(), bytes.size(), MSG_NOSIGNAL);
				if(written <= 0) return;
				bytes.remove_prefix(static_cast<std::size_t>(written));
			}
		}

		std::string read(std::size_t most) override {
			std::string bytes(most, '\0');
			const ssize_t received = ::recv(descriptor, bytes.data(), bytes.size(), 0);
			bytes.resize(static_cast<std::size_t>(std::max<ssize_t>(received, 0)));
			return bytes;
		}

	private:
		int descriptor;
	};

	class tlsConnection : public servedConnection {
	public:
		explicit tlsConnection(SSL* session) : session(session) {}

		void write(std::string_view bytes) override {
			if(!bytes.empty()) SSL_write(session, bytes.data(), static_cast<int>(bytes.size()));
		}

		std::string read(std::size_t most) override {
			std::string bytes(most, '\0');
			const int received = SSL_read(session, bytes.data(), static_cast<int>(most));
			bytes.resize(static_cast<std::size_t>(std::max(received, 0)));
			return bytes;
		}

	private:
		SSL* session;
	};

	void serveTls(int descriptor, const fakeServer::connectionHandler& handler, SSL_CTX* context) {
		SSL* session = SSL_new(context);
		SSL_set_fd(session, descriptor);
		if(SSL_accept(session) == 1) {
			tlsConnection connection(session);
			handler(connection);
			SSL_shutdown(session);
		}
		SSL_free(session);
	}

	// Nothing for a server without TLS.
	SSL_CTX* contextFor(const std::string& pemPath) {
		if(pemPath.empty()) return nullptr;
		SSL_CTX* context = SSL_CTX_new(TLS_server_method());
		SSL_CTX_use_certificate_chain_file(context, pemPath.c_str());
		SSL_CTX_use_PrivateKey_file(context, pemPath.c_str(), SSL_FILETYPE_PEM);
		return context;
	}

	// Returns only when it can take no more connections: the server is stopped by a signal.
	int serveForever(int listener, const fakeServer::connectionHandler& handler, const std::string& pemPath) {
		// The system takes the ended processes of connections away by itself.
		std::signal(SIGCHLD, SIG_IGN);
		std::signal(SIGPIPE, SIG_IGN);
		SSL_CTX* context = contextFor(pemPath);
		while(true) {
			const int accepted = ::accept(listener, nullptr, nullptr);
			if(accepted < 0 && (errno == EINTR || errno == ECONNABORTED)) continue;
			if(accepted < 0) return 1;
			if(::fork() == 0) {
				::close(listener);
				if(context == nullptr) {
					plainConnection connection(accepted);
					handler(connection);
				} else {
					serveTls(accepted, handler, context);
				}
				::shutdown(accepted, SHUT_WR);
				::_exit(0);
			}
			::close(accepted);
		}
	}

	webRequest requestFrom(servedConnection& connection) {
		std::string received;
		while(!text::contains(received, HEAD_END)) {
			const std::string bytes = connection.read(MESSAGE_BYTES);
			if(bytes.empty()) return {};
			received += bytes;
		}
		const std::size_t headEnd = received.find(HEAD_END);
		const Strings lines = text::split("\r\n", received.substr(0, headEnd));
		Strings words = text::split(" ", lines[0]);
		words.resize(3);
		webRequest request;
		request.method = words[0];
		request.target = words[1];
		request.path = request.target.substr(0, request.target.find('?'));
		if(request.path.size() < request.target.size()) request.query = request.target.substr(request.path.size() + 1);
		for(const std::string& line : lines) {
			const std::size_t colon = line.find(':');
			if(colon != std::string::npos && line != lines[0]) {
				request.headers[text::lower(line.substr(0, colon))] = text::trim(line.substr(colon + 1));
			}
		}
		request.body = received.substr(headEnd + HEAD_END.size());
		const auto length = static_cast<std::size_t>(text::toInteger(request.header("Content-Length")));
		while(request.body.size() < length) {
			const std::string bytes = connection.read(MESSAGE_BYTES);
			if(bytes.empty()) break;
			request.body += bytes;
		}
		return request;
	}

	std::string reasonFor(int status) {
		static const std::map<int, std::string> REASONS = {{200, "OK"}, {201, "Created"}, {204, "No Content"},
			{301, "Moved Permanently"}, {302, "Found"}, {304, "Not Modified"}, {307, "Temporary Redirect"},
			{308, "Permanent Redirect"}, {400, "Bad Request"}, {401, "Unauthorized"}, {403, "Forbidden"},
			{404, "Not Found"}, {405, "Method Not Allowed"}, {429, "Too Many Requests"}, {500, "Internal Server Error"},
			{502, "Bad Gateway"}, {503, "Service Unavailable"}};
		const auto found = REASONS.find(status);
		if(found == REASONS.end()) return "Status";
		return found->second;
	}

	bool hasHeader(const webReply& reply, const std::string& name) {
		for(const auto& [given, value] : reply.headers) {
			if(text::lower(given) == name) return true;
		}
		return false;
	}

	std::string messageOf(const webReply& reply, bool isHead) {
		std::string message = "HTTP/1.1 " + std::to_string(reply.status) + " " + reasonFor(reply.status) + "\r\n";
		for(const auto& [name, value] : reply.headers) message += name + ": " + value + "\r\n";
		if(!hasHeader(reply, "content-type")) message += "Content-Type: text/html; charset=UTF-8\r\n";
		if(!hasHeader(reply, "content-length")) {
			message += "Content-Length: " + std::to_string(reply.body.size()) + "\r\n";
		}
		message += "Connection: close\r\n\r\n";
		if(!isHead) message += reply.body;
		return message;
	}

	std::string typeOf(const std::string& path) {
		static const std::map<std::string, std::string> TYPES = {{"html", "text/html; charset=UTF-8"},
			{"css", "text/css"}, {"js", "text/javascript"}, {"json", "application/json"},
			{"txt", "text/plain; charset=UTF-8"}, {"png", "image/png"}, {"xml", "text/xml"}};
		const auto found = TYPES.find(files::extensionOf(path));
		if(found == TYPES.end()) return "application/octet-stream";
		return found->second;
	}

	std::string sixteenBits(int number) {
		return {static_cast<char>(number >> 8 & 0xFF), static_cast<char>(number & 0xFF)};
	}

	std::string addressBytes(int family, const std::string& address) {
		std::string bytes(16, '\0');
		::inet_pton(family, address.c_str(), bytes.data());
		if(family == AF_INET) bytes.resize(4);
		return bytes;
	}

	int answerForever(int socket, const std::function<std::string(const std::string&)>& answer) {
		while(true) {
			sockaddr_in asker = {};
			socklen_t size = sizeof(asker);
			std::string query(MESSAGE_BYTES, '\0');
			const ssize_t received = ::recvfrom(socket, query.data(), query.size(), 0,
				reinterpret_cast<sockaddr*>(&asker), &size);
			if(received == 0 || (received < 0 && errno == EINTR)) continue;
			if(received < 0) return 1;
			query.resize(static_cast<std::size_t>(received));
			const std::string reply = answer(query);
			if(reply.empty()) continue;
			::sendto(socket, reply.data(), reply.size(), 0, reinterpret_cast<sockaddr*>(&asker), size);
		}
	}

	constexpr int DNS_A = 1;
	constexpr int DNS_NS = 2;
	constexpr int DNS_CNAME = 5;
	constexpr int DNS_PTR = 12;
	constexpr int DNS_MX = 15;
	constexpr int DNS_TXT = 16;
	constexpr int DNS_AAAA = 28;
	constexpr int NO_SUCH_NAME = 3;

	std::string zoneAnswer(const std::string& query) {
		static const std::map<std::string, std::map<int, std::string>> ZONE = {
			{"ft.test", {{DNS_A, addressBytes(AF_INET, "127.0.0.7")}, {DNS_AAAA, addressBytes(AF_INET6, "::7")},
				{DNS_MX, sixteenBits(10) + fakeDnsServer::encodedName("mail.ft.test")}, {DNS_TXT, "\x0Bv=spf1 -all"},
				{DNS_NS, fakeDnsServer::encodedName("ns1.ft.test")}}},
			{"empty.ft.test", {}},
			{"noaddress.ft.test", {{DNS_NS, fakeDnsServer::encodedName("ns1.ft.test")}}},
			{"7.0.0.127.in-addr.arpa", {{DNS_PTR, fakeDnsServer::encodedName("ft.test")}}},
		};
		auto [name, type] = fakeDnsServer::askedIn(query);
		Strings records;
		if(name == "www.ft.test") {
			records.push_back(fakeDnsServer::record(name, DNS_CNAME, fakeDnsServer::encodedName("ft.test")));
			name = "ft.test";
		}
		const auto zone = ZONE.find(name);
		if(zone == ZONE.end()) return fakeDnsServer::replyTo(query, records, NO_SUCH_NAME);
		const auto data = zone->second.find(type);
		if(data != zone->second.end()) records.push_back(fakeDnsServer::record(name, type, data->second));
		return fakeDnsServer::replyTo(query, records);
	}
}

loopbackSocket::loopbackSocket(const socketOptions& options) : address(options.address) {
	int kind = SOCK_STREAM;
	if(options.isUdp) kind = SOCK_DGRAM;
	own = ::socket(AF_INET, kind | SOCK_CLOEXEC, 0);
	const int on = 1;
	if(options.sharesPort) ::setsockopt(own, SOL_SOCKET, SO_REUSEPORT, &on, sizeof(on));
	if(!options.isUdp) ::setsockopt(own, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	sockaddr_in place = {};
	place.sin_family = AF_INET;
	place.sin_port = htons(static_cast<std::uint16_t>(options.port));
	::inet_pton(AF_INET, options.address.c_str(), &place.sin_addr);
	socklen_t size = sizeof(place);
	bool isMade = ::bind(own, reinterpret_cast<const sockaddr*>(&place), size) == 0;
	if(isMade && !options.isUdp && options.listens) isMade = ::listen(own, options.backlog) == 0;
	if(!isMade) {
		const std::string reason = std::strerror(errno);
		close();
		fail("no socket on " + address + ":" + std::to_string(options.port) + " for the test: " + reason);
	}
	::getsockname(own, reinterpret_cast<sockaddr*>(&place), &size);
	ownPort = ntohs(place.sin_port);
}

loopbackSocket::loopbackSocket(loopbackSocket&& other) noexcept
	: own(std::exchange(other.own, -1)), ownPort(other.ownPort), address(other.address) {}

loopbackSocket::~loopbackSocket() {
	close();
}

std::string loopbackSocket::place() const {
	return address + ":" + portText();
}

void loopbackSocket::close() {
	if(own >= 0) ::close(own);
	own = -1;
}

int loopbackSocket::unusedPort() {
	return loopbackSocket().port();
}

std::string webRequest::header(const std::string& name) const {
	const auto found = headers.find(text::lower(name));
	if(found == headers.end()) return "";
	return found->second;
}

fakeServer::fakeServer(const connectionHandler& handler, const std::string& pemPath, int port)
	: fakeServer(loopbackSocket({.port = port}), handler, pemPath) {}

fakeServer::fakeServer(loopbackSocket socket, const connectionHandler& handler, const std::string& pemPath)
	: ownPort(socket.port()), isTls(!pemPath.empty()),
	server([&]() { return serveForever(socket.descriptor(), handler, pemPath); }) {}

fakeServer fakeServer::web(const webHandler& handler, const std::string& pemPath, int port) {
	loopbackSocket socket({.port = port});
	const int ownPort = socket.port();
	return fakeServer(std::move(socket), [handler, ownPort](servedConnection& connection) {
		webRequest request = requestFrom(connection);
		request.port = ownPort;
		if(!request.method.empty()) connection.write(messageOf(handler(request), request.method == "HEAD"));
	}, pemPath);
}

fakeServer fakeServer::ofFolder(const std::string& folder) {
	return web([folder](const webRequest& request) -> webReply {
		std::string path = folder + request.path;
		if(files::isFolder(path)) path = text::trimRight(path, "/") + "/index.html";
		const std::optional<std::string> content = files::read(path);
		if(!content) return {.status = 404, .body = "<h1>Not Found</h1>\n"};
		return {.headers = {{"Content-Type", typeOf(path)}}, .body = *content};
	});
}

std::string fakeServer::url() const {
	std::string scheme = "http";
	if(isTls) scheme = "https";
	return scheme + "://127.0.0.1:" + portText();
}

fakeDnsServer::fakeDnsServer() : fakeDnsServer(zoneAnswer) {}

fakeDnsServer::fakeDnsServer(const std::function<std::string(const std::string&)>& answer)
	: fakeDnsServer(loopbackSocket({.isUdp = true}), answer) {}

fakeDnsServer::fakeDnsServer(loopbackSocket socket, const std::function<std::string(const std::string&)>& answer)
	: ownPort(socket.port()), server([&]() { return answerForever(socket.descriptor(), answer); }) {}

std::string fakeDnsServer::encodedName(const std::string& name) {
	std::string bytes;
	for(const std::string& label : text::split(".", text::trimRight(name, "."))) {
		bytes += static_cast<char>(label.size());
		bytes += label;
	}
	return bytes + '\0';
}

std::string fakeDnsServer::record(const std::string& name, int type, const std::string& data) {
	constexpr int INTERNET = 1;
	constexpr int SECONDS_TO_LIVE = 300;
	return encodedName(name) + sixteenBits(type) + sixteenBits(INTERNET) + sixteenBits(0) + sixteenBits(SECONDS_TO_LIVE)
		+ sixteenBits(static_cast<int>(data.size())) + data;
}

namespace {
	constexpr std::size_t HEADER_BYTES = 12;

	// Past the name and its two numbers.
	std::size_t questionEnd(const std::string& query) {
		std::size_t at = HEADER_BYTES;
		while(at < query.size() && query[at] != '\0') at += static_cast<unsigned char>(query[at]) + 1;
		return at + 5;
	}
}

std::pair<std::string, int> fakeDnsServer::askedIn(const std::string& query) {
	const std::size_t end = questionEnd(query);
	if(end > query.size()) return {"", 0};
	Strings labels;
	std::size_t at = HEADER_BYTES;
	while(query[at] != '\0') {
		const auto length = static_cast<unsigned char>(query[at]);
		labels.push_back(query.substr(at + 1, length));
		at += length + 1;
	}
	const int type = static_cast<unsigned char>(query[at + 1]) << 8 | static_cast<unsigned char>(query[at + 2]);
	return {text::lower(text::join(".", labels)), type};
}

std::string fakeDnsServer::replyTo(const std::string& query, const Strings& records, int code) {
	constexpr int ANSWERED = 0x8180;
	const std::string question = query.substr(HEADER_BYTES, questionEnd(query) - HEADER_BYTES);
	return query.substr(0, 2) + sixteenBits(ANSWERED | code) + sixteenBits(1)
		+ sixteenBits(static_cast<int>(records.size())) + sixteenBits(0) + sixteenBits(0) + question
		+ text::join("", records);
}
