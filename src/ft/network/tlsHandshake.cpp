#include "tlsHandshake.h"

#include "networkTarget.h"
#include "opensslReason.h"
#include "wallClock.h"
#include "wording.h"

#include <cerrno>
#include <cstring>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <poll.h>

namespace {
	struct releaseContext {
		void operator()(SSL_CTX* context) const { SSL_CTX_free(context); }
	};

	struct releaseSession {
		void operator()(SSL* session) const { SSL_free(session); }
	};

	using contextPointer = std::unique_ptr<SSL_CTX, releaseContext>;
	using sessionPointer = std::unique_ptr<SSL, releaseSession>;

	contextPointer clientContext() {
		return contextPointer(SSL_CTX_new(TLS_client_method()));
	}

	// One that asks for the server of this name on the socket; nothing when OpenSSL cannot make it, as where its
	// settings leave it no cipher.
	sessionPointer sessionOn(int socket, const std::string& serverName) {
		const contextPointer context = clientContext();
		if(!context) return nullptr;
		if(SSL_CTX_set_min_proto_version(context.get(), TLS1_VERSION) != 1) return nullptr;
		SSL_CTX_set_verify(context.get(), SSL_VERIFY_NONE, nullptr);
		sessionPointer session(SSL_new(context.get()));
		if(!session || SSL_set_fd(session.get(), socket) != 1) return nullptr;
		if(networkTarget::isAddress(serverName)) return session;
		if(SSL_set_tlsext_host_name(session.get(), serverName.c_str()) != 1) return nullptr;
		return session;
	}

	// '' once the handshake completed, else OpenSSL's own reason, "wrong version number", or the system's.
	std::string shakeHands(SSL* session, int socket, double deadline) {
		ERR_clear_error();
		while(true) {
			const int answered = SSL_connect(session);
			if(answered == 1) return "";
			const int systemProblem = errno;
			const int wants = SSL_get_error(session, answered);
			if(wants != SSL_ERROR_WANT_READ && wants != SSL_ERROR_WANT_WRITE) {
				const unsigned long problem = ERR_peek_last_error();
				if(ERR_GET_REASON(problem) == SSL_R_UNEXPECTED_EOF_WHILE_READING) {
					return "the server closed the connection or did not answer";
				}
				if(problem != 0 && !ERR_SYSTEM_ERROR(problem)) return opensslReason::of(problem);
				return std::string("SSL: ") + std::strerror(systemProblem);
			}
			pollfd waiting = {socket, POLLIN, 0};
			if(wants == SSL_ERROR_WANT_WRITE) waiting.events = POLLOUT;
			const double left = deadline - wallClock::preciseNow();
			if(left <= 0 || ::poll(&waiting, 1, static_cast<int>(left * 1000) + 1) == 0) {
				return "SSL: Handshake timed out";
			}
		}
	}

	std::vector<certificatePointer> chainOf(SSL* session) {
		std::vector<certificatePointer> chain;
		STACK_OF(X509)* sent = SSL_get_peer_cert_chain(session);
		const int count = sk_X509_num(sent);
		for(int index = 0; index < count; index++) {
			X509* certificate = sk_X509_value(sent, index);
			X509_up_ref(certificate);
			chain.emplace_back(certificate);
		}
		return chain;
	}
}

tlsHandshake tlsHandshake::on(int socket, const std::string& givenName, int timeoutSeconds) {
	tlsHandshake handshake;
	ERR_clear_error();
	const sessionPointer session = sessionOn(socket, networkTarget::withoutFinalDot(givenName));
	if(!session) {
		handshake.failure = "no TLS session can be made: " + opensslReason::of(ERR_peek_last_error());
		return handshake;
	}
	const double started = wallClock::preciseNow();
	handshake.failure = shakeHands(session.get(), socket, started + timeoutSeconds);
	handshake.milliseconds = duration::millisecondsSince(started);
	if(!handshake.failure.empty()) return handshake;
	handshake.completed = true;
	handshake.protocol = SSL_get_version(session.get());
	handshake.cipher = SSL_get_cipher_name(session.get());
	handshake.bits = SSL_get_cipher_bits(session.get(), nullptr);
	handshake.chain = chainOf(session.get());
	return handshake;
}

int tlsHandshake::securityLevel() {
	const contextPointer context = clientContext();
	if(!context) return 0;
	return SSL_CTX_get_security_level(context.get());
}
