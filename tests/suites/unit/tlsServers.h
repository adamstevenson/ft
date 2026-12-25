#pragma once
#include "fakeServers.h"
#include "testCertificates.h"

// What the tls and reach tests connect to.
namespace tlsServers {
	inline testCertificate::request leafRequest() {
		return {.commonName = "ft.test", .names = {"DNS:ft.test", "DNS:*.ft.test", "IP:127.0.0.1"}};
	}

	// It closes each connection as soon as the handshake is done.
	inline fakeServer showing(const std::string& pemPath) {
		return fakeServer([](servedConnection&) {}, pemPath);
	}

	// A port that does not speak TLS.
	inline fakeServer plain() {
		return fakeServer([](servedConnection& connection) { connection.write("HTTP/1.0 400 Bad Request\r\n\r\n"); });
	}
}
