// Answers of http, reach and dns that were once wrong, from servers of the tests' own.
#include "fakeServers.h"
#include "files.h"
#include "regex.h"
#include "testArchives.h"
#include "testCase.h"
#include "testCertificates.h"
#include "wallClock.h"

namespace {
	const std::string BROKE_OFF = "the server closed the connection";

	// "me" for the login me:secret.
	std::string userOf(const webRequest& request) {
		const std::string login = request.header("Authorization");
		if(login.empty()) return "none";
		if(login == "Basic bWU6c2VjcmV0") return "me";
		return login;
	}

	webReply jsonReply(const std::string& body) {
		return {.headers = {{"Content-Type", "application/json"}}, .body = body};
	}

	webReply numberedPage(const webRequest& request) {
		const long long page = std::max(1LL, text::toInteger(text::replace("page=", "", request.query)));
		webReply reply = jsonReply("[" + std::to_string(page) + "]");
		reply.headers.emplace_back("Link", "</style.css>; rel=preload");
		if(page < 3) {
			reply.headers.emplace_back("Link", "</pages?page=" + std::to_string(page + 1) + ">; title=\"a, b\"; rel=\"next\"");
		}
		return reply;
	}

	void nextPages(testCase& test) {
		const fakeServer site = fakeServer::web([](const webRequest& request) -> webReply {
			if(request.path == "/pages") return numberedPage(request);
			webReply reply = jsonReply(Json::list({userOf(request)}).plain());
			if(request.path == "/self") reply.headers.emplace_back("Link", "</self>; rel=\"next\"");
			if(request.path == "/members/page/1") reply.headers.emplace_back("Link", "<../page/2#top>; rel=\"next\"");
			return reply;
		});
		test.answers("the next page in a second Link header, after a quoted comma",
			test.ft({"http", "--paginate", "9", site.url() + "/pages"}), 0, "3 pages, 3 items");
		test.answers("a page that links to itself", test.ft({"http", "--paginate", "9", site.url() + "/self"}), 0,
			"the pages stop early: page 1 links to " + site.url() + "/self, which was read already");
		test.answers("the next page has the login of the url",
			test.ft({"http", "--paginate", "9", "http://me:secret@127.0.0.1:" + site.portText() + "/members/page/1"}), 0,
			"joined:\n[\"me\",\"me\"]");
	}

	void digitsOfBodies(testCase& test) {
		const std::string numbers =
			R"({"id":12345678901234567890123,"rate":0.12345678901234567891,"whole":2.0,"huge":1e999})";
		const fakeServer site = fakeServer::web([&numbers](const webRequest& request) -> webReply {
			if(request.path == "/id") return jsonReply(R"({"id":18446744073709551613})");
			if(request.path == "/other/id") return jsonReply(R"({"id":18446744073709551614})");
			if(request.path == "/rate") return jsonReply(R"({"rate":0.12345678901234567891})");
			if(request.path == "/other/rate") return jsonReply(R"({"rate":0.12345678901234567892})");
			return jsonReply(numbers);
		});
		const std::string other = site.url() + "/other";
		test.answers("a long id keeps its digits", test.ft({"http", site.url() + "/id"}), 0, "18446744073709551613");
		test.answers("two long ids differ", test.ft({"http", "--compare", other, site.url() + "/id"}), 0, "1 key differs");
		test.answers("two long decimals differ", test.ft({"http", "--compare", other, site.url() + "/rate"}), 0,
			"0.12345678901234567892");
		test.answers("numbers are shown as they are written", test.ft({"http", site.url() + "/numbers"}), 0, numbers);
	}

	void packedBody(testCase& test) {
		const std::string packed = testArchives::gzip(std::string(70000000, 'a'), 1);
		const fakeServer site = fakeServer::web([&packed](const webRequest&) -> webReply {
			return {.headers = {{"Content-Type", "application/json"}, {"Content-Encoding", "gzip"}}, .body = packed};
		});
		test.answers("the most a body may hold counts it unpacked", test.ft({"http", site.url() + "/packed"}), 2,
			"the body passed 64MB");
	}

	void charsetsOfBodies(testCase& test) {
		const fakeServer site = fakeServer::web([](const webRequest& request) -> webReply {
			if(request.path == "/latin") {
				return {.headers = {{"Content-Type", "text/plain; charset=iso-8859-1"}}, .body = "caf\xE9 \x80\n"};
			}
			if(request.path == "/page") {
				return {.headers = {{"Content-Type", "text/html"}},
					.body = "<html><head><meta charset='windows-1251'></head><body>\xCF\xF0\xE8</body></html>"};
			}
			return {.headers = {{"Content-Type", "text/plain"}}, .body = "caf\xE9\n"};
		});
		test.answers("a body in the charset its header names", test.ft({"http", site.url() + "/latin"}), 0,
			"caf\u00E9 \u20AC");
		test.answers("a page in the charset it names", test.ft({"http", site.url() + "/page"}), 0, "\u041F\u0440\u0438");
		test.answers("a body whose charset nobody names", test.ft({"http", site.url() + "/unnamed"}), 0, "binary");
	}

	void longPages(testCase& test) {
		const fakeServer site = fakeServer::web([](const webRequest& request) -> webReply {
			webReply reply = {.headers = {{"Content-Type", "text/html"}}};
			if(request.path == "/long") {
				reply.body = "<html><body>" + text::repeat("<p>caf\u00E9  au lait</p>\n", 50000) + "</body></html>";
			} else {
				reply.body = "<html><HEAD ><title>Shop</title></HEAD ><body><template-row>kept</template-row><script>"
					+ text::repeat("if(a<b) { hidden(\"<p>\"); } ", 60000) + "</script><!-- " + text::repeat("hidden ", 200000)
					+ "--><p>shown" + std::to_string(request.path.size()) + "</p><svg>never closed</body></html>";
			}
			return reply;
		});
		const programAnswer read = test.ft({"http", site.url() + "/long"});
		test.inTime("a long page is read quickly", read, 3);
		const std::string page = test.ft({"http", site.url() + "/script"}).all();
		test.check("the text of a page is without its long script and comment",
			!text::contains(page, "hidden") && text::contains(page, "kept") && text::contains(page, "shown7"), page);
		const std::string compared = test.ft({"http", "--compare", site.url() + "/other", site.url() + "/script"}).all();
		test.check("nor are they compared",
			!text::contains(compared, "hidden") && text::contains(compared, "shown13"), compared);
	}

	void hostsOfRequests(testCase& test) {
		const fakeServer site = fakeServer::web([](const webRequest& request) -> webReply {
			if(request.path == "/away") {
				return {.status = 302, .headers = {{"Location", "http://localhost:" + std::to_string(request.port) + "/user"}}};
			}
			return jsonReply(Json::object({{"user", userOf(request)}, {"host", request.header("Host")}}).plain());
		});
		test.answers("a host leaves the url its user",
			test.ft({"http", "--host", "site.test", "http://me:secret@127.0.0.1:" + site.portText() + "/user"}), 0,
			R"({"user":"me","host":"site.test"})");
		test.answers("a Host header stays with the host it was given for",
			test.ft({"http", "--headers", site.url() + "/away"}, {.input = "Host: site.test\n"}), 0,
			R"({"user":"none","host":"localhost:)" + site.portText() + "\"}");
		test.answers("and is given in one place",
			test.ft({"http", "--host", "one.test", "--headers", site.url() + "/user"}, {.input = "host: two.test\n"}), 1,
			"host is the Host header, and headers holds one too");
		test.answers("a port is a number", test.ft({"http", "http://127.0.0.1:80ab/"}), 1,
			"is not an http:// or https:// URL");
	}

	// The path of a request whose head has come whole.
	std::string askedPath(servedConnection& connection) {
		std::string received;
		while(!text::contains(received, "\r\n\r\n")) {
			const std::string bytes = connection.read(4096);
			if(bytes.empty()) return "";
			received += bytes;
		}
		return text::split(" ", received)[1];
	}

	// A line now and then, for longer than the request is given.
	void sendEvents(servedConnection& connection) {
		constexpr int EVENTS = 100;
		for(int event = 0; event < EVENTS; event++) {
			connection.write("data: tick\n\n");
			wallClock::sleep(0.05);
		}
	}

	// Answers that end before what their heads promise.
	void answerInPart(servedConnection& connection) {
		static const std::map<std::string, std::string> ANSWERS = {
			{"/broken", "500 Internal Server Error\r\nContent-Type: text/plain\r\nContent-Length: 5000\r\n\r\n"
				"stack trace caf\xC3"},
			{"/garbled", "503 Service Unavailable\r\nContent-Encoding: gzip\r\nContent-Length: 9\r\n\r\nnot a zip"},
			{"/list", "200 OK\r\nContent-Type: application/json\r\nContent-Length: 3\r\n\r\n[1]"},
			{"/half/list", "200 OK\r\nContent-Type: application/json\r\nContent-Length: 30\r\n\r\n[1]"},
			{"/events", "200 OK\r\nContent-Type: text/event-stream\r\n\r\n"},
			{"/download", "200 OK\r\nContent-Length: 200000000\r\n\r\n"},
		};
		const std::string path = askedPath(connection);
		const auto answer = ANSWERS.find(path);
		if(answer != ANSWERS.end()) connection.write("HTTP/1.1 " + answer->second);
		if(path == "/events") sendEvents(connection);
	}

	void answersThatBreakOff(testCase& test) {
		const fakeServer raw(answerInPart);
		const programAnswer broken = test.ft({"http", raw.url() + "/broken"});
		test.answers("an answer that breaks off has its status", broken, 0, "500 Internal Server Error");
		test.answers("and says so", broken, 0, "; the answer broke off: " + BROKE_OFF + " before the end of the body");
		test.answers("and shows what came", broken, 0, "\nstack trace caf\n");
		test.answers("and one that does not unpack", test.ft({"http", raw.url() + "/garbled"}), 0,
			"the answer broke off: the body is not in the encoding its header names");
		test.answers("several urls say it on the row", test.ft({"http", raw.url() + "/list", raw.url() + "/broken"}), 0,
			"the answer broke off");
		test.answers("half a body is not saved", test.ft({"http", "--save", "half.txt", raw.url() + "/broken"}), 1,
			"the body was not saved to half.txt, as the answer broke off");
		test.check("nor is a file left", !files::exists("half.txt"));
		test.answers("half a page is no page", test.ft({"http", "--paginate", "9", raw.url() + "/half/list"}), 0,
			"/half/list broke off: " + BROKE_OFF);
		test.answers("half a body is compared aloud",
			test.ft({"http", "--compare", raw.url() + "/half", raw.url() + "/list"}), 0,
			"the answer of B broke off: " + BROKE_OFF);
		test.answers("HEAD tells the size of any download", test.ft({"http", "--method", "HEAD", raw.url() + "/download"}), 0,
			"200 OK");
	}

	void answerThatNeverEnds(testCase& test) {
		const fakeServer raw(answerInPart);
		test.answers("an answer that never ends too", test.ft({"http", "--timeout", "1", raw.url() + "/events"}), 0,
			"the answer broke off: it timed out after 1 s");
	}

	void uncheckedCertificates(testCase& test) {
		test.write("server.pem", testCertificate({.commonName = "localhost"}).withKey());
		const fakeServer raw(answerInPart);
		const fakeServer pinned(answerInPart, test.pathOf("server.pem"));
		const std::string list = pinned.url() + "/list";
		const std::vector<Strings> requests = {{list}, {list, pinned.url() + "/garbled"}, {"--paginate", "9", list},
			{"--compare", raw.url(), list}};
		for(const Strings& request : requests) {
			Strings arguments = {"http", "--host", "site.test"};
			arguments.insert(arguments.end(), request.begin(), request.end());
			const std::string answer = test.ft(arguments).all();
			const Strings withoutLast(request.begin(), request.end() - 1);
			test.check("a certificate that was not checked is said once: " + text::join(" ", withoutLast), text::countOf(answer,
				"the TLS certificate of site.test was not checked, because host pins its address") == 1, answer);
		}
	}

	void reachedPorts(testCase& test) {
		const testCertificate certificate({.commonName = "localhost"});
		test.write("server.pem", certificate.withKey());
		// It takes one connection at a time, where fakeServer takes any number, and says so once it takes the first.
		startedProgram server({"openssl", "s_server", "-accept", "127.0.0.1:0", "-key", "server.pem", "-cert", "server.pem"},
			{.isSpokenTo = true});
		std::string line = "none yet";
		while(!line.empty() && !text::startsWith(line, "ACCEPT ")) line = server.line().value_or("");
		if(line.empty()) test.stop("openssl s_server did not start");
		const std::string place = line.substr(line.find(' ') + 1);
		test.answers("a server that takes one connection at a time is reached twice",
			test.ft({"reach", "--timeout", "2", place, "https://" + place}), 0, "2 of 2 reached");
		constexpr long long PAST_32_BITS = 4294967296;
		const long long port = text::toInteger(place.substr(place.find(':') + 1));
		test.answers("a port too large is refused with a host too",
			test.ft({"reach", "--host", "127.0.0.1", std::to_string(PAST_32_BITS + port)}), 1, "port");
		test.answers("a datagram that could not be sent is said",
			test.ft({"reach", "--udp", "--timeout", "1", "--payload", std::string(70000, 'x'), place}), 2,
			"could not send: Message too long");
	}

	constexpr int DNS_A = 1;
	constexpr int DNS_CNAME = 5;
	constexpr int DNS_MX = 15;
	constexpr int DNS_TXT = 16;
	constexpr int DNS_AAAA = 28;
	constexpr int SERVER_FAILED = 2;
	constexpr int NO_SUCH_NAME = 3;

	// Whether /etc/hosts gives localhost this address, written as a pattern.
	bool isLocalhostAt(const std::string& address) {
		return regex::matches("~^" + address + R"(\s(.*\s)?localhost(\s|$)~m)", files::read("/etc/hosts").value_or(""));
	}

	std::string mailRecord(const std::string& name) {
		return fakeDnsServer::record(name, DNS_MX, std::string("\0\x0A", 2) + fakeDnsServer::encodedName("mail.test"));
	}

	std::string localhostAnswer(const std::string& query, int type) {
		Strings records;
		if(type == DNS_A) records = {fakeDnsServer::record("localhost", type, std::string("\x7F\0\0\x01", 4))};
		if(type == DNS_AAAA && isLocalhostAt("::1")) {
			records = {fakeDnsServer::record("localhost", type, std::string(15, '\0') + "\x01")};
		}
		if(type == DNS_MX) records = {mailRecord("localhost")};
		return fakeDnsServer::replyTo(query, records);
	}

	std::string textAnswer(const std::string& query, const std::string& name, const std::string& text) {
		return fakeDnsServer::replyTo(query,
			{fakeDnsServer::record(name, DNS_TXT, static_cast<char>(text.size()) + text)});
	}

	// Every name has an A and an MX record; for AAAA, failing.test gets SERVFAIL. stale.test is an alias of a name that
	// does not exist, escaped.test has a TXT record of each character that dig escapes, latin.test one that is not UTF-8,
	// and localhost is what /etc/hosts says.
	std::string oddAnswer(const std::string& query) {
		const auto [name, type] = fakeDnsServer::askedIn(query);
		if(name == "stale.test") {
			return fakeDnsServer::replyTo(query,
				{fakeDnsServer::record(name, DNS_CNAME, fakeDnsServer::encodedName("gone.test"))}, NO_SUCH_NAME);
		}
		if(name == "localhost") return localhostAnswer(query, type);
		if(name == "escaped.test") return textAnswer(query, name, "say \"h\u00E9\" C:\\ 100;\n");
		if(name == "latin.test") return textAnswer(query, name, "caf\xE9");
		if(name == "failing.test" && type == DNS_AAAA) return fakeDnsServer::replyTo(query, {}, SERVER_FAILED);
		Strings records;
		if(type == DNS_A) records = {fakeDnsServer::record(name, type, std::string("\x0A\0\0\x01", 4))};
		if(type == DNS_MX) records = {mailRecord(name)};
		return fakeDnsServer::replyTo(query, records);
	}

	void namesOfDns(testCase& test) {
		const fakeDnsServer names(oddAnswer);
		test.answers("a type the server failed on is not said to be missing",
			test.ft({"dns", "--server", names.place(), "failing.test"}), 0,
			"failing.test: 1 A, SERVFAIL for AAAA, 1 MX, no TXT, no NS; answered by");
		const programAnswer stale = test.ft({"dns", "--server", names.place(), "stale.test"});
		test.answers("an alias of a name that does not exist", stale, 2,
			"stale.test: an alias of gone.test, which does not exist in DNS (NXDOMAIN from ");
		test.check("is in no hosts file", !text::contains(stale.all(), "/etc/hosts maps it"), stale.all());
		if(isLocalhostAt(R"(127\.0\.0\.1)")) {
			test.answers("a hosts file that agrees with DNS is noted once",
				test.ft({"dns", "--server", names.place(), "localhost"}), 0, "\nnote: /etc/hosts maps localhost to ");
		}
		test.write("names.txt", "stale.test\n");
		test.answers("a name is never an option of dig",
			test.ft({"dns", "--server", names.place(), "--type", "A", "--", "-fnames.txt"}), 0, "-fnames.txt: 1 A;");
	}

	void textsOfDns(testCase& test) {
		const fakeDnsServer names(oddAnswer);
		const auto dataOf = [&](const std::string& name) {
			const Json record = test.ft({"--records", "dns", "--server", names.place(), "--type", "TXT", name}).json();
			return record["data"];
		};
		test.same("the data has a text as it is, but for its line break", dataOf("escaped.test"),
			"say \"h\u00E9\" C:\\ 100;\\010\tTXT\n");
		test.same("one that is not UTF-8 keeps its escapes", dataOf("latin.test"), "caf\\233\tTXT\n");
	}

	const testGroup GROUP("data", {{"next pages", nextPages}, {"digits of bodies", digitsOfBodies},
		{"a packed body", packedBody}, {"charsets of bodies", charsetsOfBodies}, {"long pages", longPages},
		{"hosts of requests", hostsOfRequests}, {"answers that break off", answersThatBreakOff},
		{"an answer that never ends", answerThatNeverEnds}, {"unchecked certificates", uncheckedCertificates},
		{"reached ports", reachedPorts}, {"names of DNS", namesOfDns}, {"texts of DNS", textsOfDns}});
}
