// ft reach and tls: which port a target gets, a slow lookup and one that fails for now, and what is said of a host whose
// addresses or handshakes fail.
#include "fakeServers.h"
#include "networkTarget.h"
#include "process.h"
#include "tcpConnection.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <cerrno>
#include <netdb.h>

namespace {
	// Stands before the C library's own functions in a program that loads it, and plays the network NETWORK names, so
	// that no socket is needed: "again" cannot look up a name for now, "slow" takes 20 seconds of the clock for it and
	// refuses what is given time to answer, "two" has an address that refuses and one without a route, and "open" takes
	// every connection and closes it.
	const std::string SHIM = R"(#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>

#ifndef RTLD_NEXT
#define RTLD_NEXT ((void*) -1L)
#endif

static time_t passed = 0;

static int isNetwork(const char* name) {
	const char* network = getenv("NETWORK");
	return network != NULL && strcmp(network, name) == 0;
}

int clock_gettime(clockid_t clock, struct timespec* now) {
	int (*own)(clockid_t, struct timespec*) = dlsym(RTLD_NEXT, "clock_gettime");
	const int answer = own(clock, now);
	now->tv_sec += passed;
	return answer;
}

int getaddrinfo(const char* host, const char* port, const struct addrinfo* wanted, struct addrinfo** found) {
	int (*own)(const char*, const char*, const struct addrinfo*, struct addrinfo**) = dlsym(RTLD_NEXT, "getaddrinfo");
	if(isNetwork("again")) return EAI_AGAIN;
	if(isNetwork("open")) return own(host, port, wanted, found);
	if(isNetwork("slow")) passed += 20;
	if(!isNetwork("two")) return own("127.0.0.1", port, wanted, found);
	const int answer = own("127.0.0.1", port, wanted, found);
	if(answer != 0) return answer;
	return own("::1", port, wanted, &(*found)->ai_next);
}

void freeaddrinfo(struct addrinfo* addresses) {
	(void) addresses;
}

int socket(int family, int kind, int protocol) {
	(void) family;
	(void) kind;
	(void) protocol;
	return open("/dev/null", O_RDWR);
}

int connect(int socket, const struct sockaddr* address, socklen_t size) {
	(void) socket;
	(void) size;
	if(isNetwork("open")) return 0;
	errno = ECONNREFUSED;
	if(address->sa_family == AF_INET6) errno = ENETUNREACH;
	if(isNetwork("slow")) errno = EINPROGRESS;
	return -1;
}

int poll(struct pollfd* waiting, nfds_t count, int milliseconds) {
	int (*own)(struct pollfd*, nfds_t, int) = dlsym(RTLD_NEXT, "poll");
	if(!isNetwork("slow")) return own(waiting, count, milliseconds);
	return milliseconds > 1000;
}

int getsockopt(int socket, int level, int option, void* value, socklen_t* size) {
	(void) socket;
	(void) level;
	(void) option;
	(void) size;
	*(int*) value = ECONNREFUSED;
	return 0;
}
)";

	// The environment in which a program meets this network; nothing where no compiler is.
	std::optional<Strings> onNetwork(testCase& test, const std::string& network) {
#ifndef __linux__
		return std::nullopt;
#endif
		if(process::find("cc").empty()) return std::nullopt;
		const std::string folder = test.newFolder();
		const std::string library = folder + "/shim.so";
		test.write(folder + "/shim.c", SHIM);
		const programAnswer made =
			programAnswer::of({"cc", "-shared", "-fPIC", "-o", library, folder + "/shim.c", "-ldl"});
		if(made.exit != 0) test.stop(made.errors);
		return testEnvironment::with({{"LD_PRELOAD", library}, {"NETWORK", network}});
	}

	void portsOfTexts(testCase& test) {
		struct readTarget {
			std::string text;
			int byText;
			int byFlag;
		};
		const std::vector<readTarget> targets = {{"db:5432", 5432, 8443}, {"web", 8443, 8443},
			{"[::1]:5432", 5432, 8443}, {"[::1]", 8443, 8443}, {"https://web", 8443, 8443},
			{"https://web:444/a", 444, 8443}, {"http://web:80", 80, 8443}};
		for(const auto& [text, byText, byFlag] : targets) {
			test.same("the port of " + text + " where its own counts first",
				networkTarget::parse(text, "8443", 0, networkTarget::portChoice::text).port, byText);
			test.same("and where that of the flag does", networkTarget::parse(text, "8443", 443).port, byFlag);
		}
		test.same("without a flag the scheme gives it",
			networkTarget::parse("https://web", "", 0, networkTarget::portChoice::text).port, 443);
	}

	void failedAddresses(testCase& test) {
		const networkAttempt mixed = tcpConnection::failed({{"::1", ENETUNREACH}, {"10.0.0.2", ETIMEDOUT},
			{"127.0.0.1", ECONNREFUSED}}, 3, 12);
		test.same("a timeout or a refusal comes before an address without a route", mixed.outcome, "timed-out");
		test.same("and each address has its problem", mixed.text, "could not be reached: 10.0.0.2 timed out, "
			"127.0.0.1 refused the connection, ::1 is unreachable: no route to its network");
		for(const int problem : {ENETUNREACH, EHOSTUNREACH, EAFNOSUPPORT, EADDRNOTAVAIL}) {
			const networkAttempt refused =
				tcpConnection::failed({{"127.0.0.1", ECONNREFUSED}, {"::1", problem}}, 3, 12);
			test.same("a refusal stands whatever keeps IPv6 away", refused.outcome, "refused");
		}
		const networkAttempt alike = tcpConnection::failed({{"10.0.0.2", ETIMEDOUT}, {"10.0.0.3", ETIMEDOUT}}, 3, 12);
		test.same("one problem of all is told once", alike.text, "timed out after 3s");
		test.same("with the time it took", alike.milliseconds, 12);
	}

	void failedLookups(testCase& test) {
		test.same("a name nobody knows does not resolve", tcpConnection::lookupProblem(EAI_NONAME), "does not resolve");
		for(const int code : {EAI_AGAIN, EAI_FAIL}) {
			test.same("a lookup without a result is told as such", tcpConnection::lookupProblem(code),
				std::string("could not be looked up: ") + ::gai_strerror(code));
		}
	}

	void portsOfTargets(testCase& test) {
		const programAnswer unusable = test.ft({"reach", "--port", "http", "127.0.0.1:1"});
		test.check("reach checks the port that no target needs", unusable.exit == 1 && unusable.complains("port"),
			unusable.all());
		const std::optional<Strings> environment = onNetwork(test, "open");
		if(!environment) return;
		const programAnswer both = test.ft({"reach", "--port", "80", "127.0.0.1:5432", "127.0.0.2"},
			{.environment = environment});
		test.check("reach uses port only for a target that names none", both.exit == 0
			&& both.verdict() == "2 of 2 reached: 127.0.0.1:5432, 127.0.0.2:80", both.all());
	}

	// Has every lookup of the programs of this test wait so many seconds before it answers.
	void slowLookups(testCase& test, const std::string& seconds) {
		test.write("bin/getent", "#!/bin/sh\nsleep " + seconds + "\necho '127.0.0.1 STREAM slow.test'\n", 0755);
		testEnvironment::set("PATH", test.pathOf("bin") + ":" + process::environmentValue("PATH"));
	}

	void lookupPastADeadServer(testCase& test) {
		slowLookups(test, "6");
		const programAnswer answer = test.ft({"reach", "slow.test:1"});
		test.check("reach waits for a lookup that one dead name server delays", answer.exit == 2
			&& answer.says("cannot reach slow.test:1: 127.0.0.1 "), answer.all());
	}

	void lookupWithoutAnswer(testCase& test) {
		slowLookups(test, "60");
		const programAnswer answer = test.ft({"reach", "slow.test:1"});
		test.check("reach does not take a lookup without an answer for a name that does not resolve", answer.exit == 2
			&& text::trim(answer.output) == "cannot reach slow.test:1: the lookup got no answer within 15 s",
			answer.all());
	}

	void failedHandshakes(testCase& test) {
		const std::optional<Strings> environment = onNetwork(test, "open");
		if(!environment) return;
		const programAnswer none = test.ft({"reach", "https://127.0.0.1:9001", "https://127.0.0.2:9002"},
			{.environment = environment});
		test.check("reach says of each target that connected why it was not reached", none.exit == 2
			&& text::startsWith(none.output, "reached none of 2: connected to 127.0.0.1:9001 in ")
			&& text::countOf(none.output, ", but the TLS handshake failed after ") == 2
			&& text::countOf(text::trim(none.output), "\n") == 0, none.all());
	}

	void failedHandshakesOfServers(testCase& test) {
		const fakeServer closing([](servedConnection&) {});
		const std::string url = "https://127.0.0.1:" + closing.portText();
		const programAnswer none = test.ft({"reach", url, url});
		test.check("so it does of servers that speak no TLS", none.exit == 2
			&& text::countOf(none.output, ", but the TLS handshake failed after ") == 2, none.all());
	}

	void lookupsOfAConnection(testCase& test) {
		const std::optional<Strings> again = onNetwork(test, "again");
		if(!again) return;
		const programAnswer later = test.ft({"tls", "web.test"}, {.environment = again});
		test.check("tls does not take a lookup that failed for now for a name that does not resolve", later.exit == 2
			&& later.says("web.test could not be looked up: ") && !later.says("does not resolve"), later.all());
		const programAnswer slow = test.ft({"tls", "web.test"}, {.environment = onNetwork(test, "slow")});
		test.check("the time of a slow lookup is not taken off that of the connection", slow.exit == 2
			&& slow.says("web.test refused the connection"), slow.all());
		const programAnswer two = test.ft({"tls", "web.test"}, {.environment = onNetwork(test, "two")});
		test.check("tls names each address with its own problem", two.exit == 2 && two.says("web.test could not be reached: "
			"127.0.0.1 refused the connection, ::1 is unreachable: no route to its network"), two.all());
	}

	const testGroup GROUP("defects", {{"ports of texts", portsOfTexts},
		{"failed addresses", failedAddresses}, {"failed lookups", failedLookups}, {"ports of targets", portsOfTargets},
		{"a lookup past a dead name server", lookupPastADeadServer},
		{"a lookup without an answer", lookupWithoutAnswer}, {"failed handshakes", failedHandshakes},
		{"failed handshakes of servers", failedHandshakesOfServers},
		{"lookups of a connection", lookupsOfAConnection}});
}
