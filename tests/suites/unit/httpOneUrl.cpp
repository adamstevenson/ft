// ft http of one url: its first line, what it shows of a body, redirects, headers sent on, and what it refuses.
#include "httpSite.h"
#include "listeningPorts.h"
#include "regex.h"
#include "testCase.h"
#include "testCertificates.h"

namespace {
	const std::string LOGIN_HEADERS = "Authorization: Bearer x\nCookie: a=b\nX-Test: 7\n";

	fakeServer startSite(const testCase& test) {
		return httpSite::start(test.pathOf("secret.txt"));
	}

	bool isOneLine(const programAnswer& answer) {
		return !text::contains(text::trim(answer.output), "\n");
	}

	void waiting(testCase& test) {
		const fakeServer server = startSite(test);
		const std::string site = server.url();
		test.check("http test server starts", listeningPorts::takesConnections(server.portText()),
			"port " + server.portText());
		const std::string bare = "127.0.0.1:" + server.portText() + "/json";
		const programAnswer asked = test.ft({"http", bare});
		const programAnswer waited = test.ft({"wait", "--http", bare, "--timeout", "5"});
		test.check("and so does wait --http", waited.exit == 0, waited.all());
		test.check("http reads host:port/path as http://", asked.exit == 0 && asked.says("200"), asked.all());

		const programAnswer met = test.ft({"wait", "--http", site + "/json", "--timeout", "5"});
		test.check("wait http is met once the URL answers 2xx", met.exit == 0 && text::startsWith(met.output, "met after")
			&& met.says(site + "/json answered with status 200"), met.all());
		const programAnswer missing = test.ft({"wait", "--http", site + "/nothere", "--status", "404", "--timeout", "5"});
		test.check("wait http with status waits for that status", missing.exit == 0 && missing.says("status 404"),
			missing.all());
		const programAnswer late = test.ft({"wait", "--http", site + "/nothere", "--timeout", "0.5"});
		test.check("wait http times out on a 404 and says what it last got", late.exit == 2 && late.says("last: status 404"),
			late.all());
	}

	void smallJson(testCase& test) {
		const fakeServer server = startSite(test);
		const std::string site = server.url();
		const std::string sitePattern = regex::quoted(site);
		const programAnswer shown = test.ft({"http", site + "/json"});
		test.check("http says what happened in its first line: method, url, status, time, size and type", shown.exit == 0
			&& regex::matches("~^GET " + sitePattern + "/json → 200 OK in \\d+ ms, \\d+ bytes application/json$~",
				shown.verdict()),
			shown.all());
		test.check("http lays out a small JSON body on one line",
			shown.says("\n{\"name\":\"ft\",\"tools\":[\"http\",\"grep\"]}\n"), shown.output);
		test.check("http prints no timing line for a fast answer", !shown.says("timing"), shown.output);
		const programAnswer headers = test.ft({"http", "--show-headers", site + "/json"});
		test.check("http --show-headers prints a timing line: dns, connect, tls, first byte and total",
			regex::matches("~^timing .*dns \\d+.*connect \\d+.*tls .*first byte \\d+.*total \\d+~m", headers.output),
			headers.output);
		const programAnswer both = test.ft({"http", site + "/json", site + "/nothere"});
		test.check("http names the local process serving each url on this machine, on the url's own line", both.exit != 1
			&& regex::matches("~^GET " + sitePattern + "/json → 200 OK[^\\n]* \\| served here by: listening on [^\\n]*pid "
				"\\d+~m", both.output), both.all());
		test.check("http of one url still shows its X-App-Version header", shown.exit == 0
			&& shown.says("\n  x-app-version: 2.4.1\n"), shown.output);
	}

	void largePage(testCase& test) {
		constexpr std::size_t MOST_BYTES = 3500;
		const fakeServer server = startSite(test);
		const std::string page = server.url() + "/page";
		const programAnswer shown = test.ft({"http", page});
		test.check("http shows an HTML page as its title and a text excerpt, not markup", shown.exit == 0
			&& shown.says("title: Big & Page") && shown.says("Welcome lorem ipsum") && !shown.says("<p>")
			&& !shown.says("var hidden") && !shown.says("color:red"), shown.output);
		test.check("http clips the body and says how much more there is", shown.output.size() < MOST_BYTES
			&& regex::matches("~^note: \\d+ more bytes~m", shown.output), std::to_string(shown.output.size()) + " bytes");
		test.check("http names the cookies a response sets but never their values",
			regex::matches("~^  set-cookie: session \\(value hidden\\)$~m", shown.output) && !shown.says("secret123")
			&& shown.says("note: cookie values are hidden; show_headers shows them"), shown.output);
		test.check("http leaves out the headers that rarely matter and keeps the X-* ones an app sets",
			!regex::matches("~^  date: ~m", shown.output) && shown.says("\n  x-custom: one\n"), shown.output);

		const programAnswer raw = test.ft({"http", "--raw", "--max-body", "300", page});
		test.check("http --raw shows the markup itself", raw.says("<p>lorem ipsum") && !raw.says("title:"), raw.output);
		const programAnswer headers = test.ft({"http", "--show-headers", page});
		test.check("http --show-headers lists every header as sent, cookie values too, as curl -i does",
			headers.says("x-custom: one") && headers.says("set-cookie: session=secret123; path=/")
			&& !headers.says("cookie values are hidden"), headers.output);
		const programAnswer bodiless = test.ft({"http", "--max-body", "0", page});
		test.check("http --max-body 0 leaves the body out", bodiless.exit == 0 && !bodiless.says("lorem")
			&& bodiless.says("200 OK"), bodiless.output);
	}

	void redirects(testCase& test) {
		const fakeServer server = startSite(test);
		const std::string site = server.url();
		const programAnswer followed = test.ft({"http", site + "/old"});
		test.check("http follows a redirect and lists the chain", followed.exit == 0 && followed.says("200 OK")
			&& followed.says("(after 1 redirect)") && followed.says("302 " + site + "/old → " + site + "/json")
			&& followed.says("\"name\":\"ft\""), followed.output);
		const programAnswer stayed = test.ft({"http", "--no-follow", site + "/old"});
		test.check("http --no-follow shows the redirect itself with its location", stayed.exit == 0
			&& stayed.says("302 Found") && stayed.says("location: /json") && !stayed.says("after 1 redirect"), stayed.output);
		test.write("secret.txt", "local secret\n");
		const programAnswer toFile = test.ft({"http", site + "/tofile"});
		test.check("http does not follow a redirect to a local file", toFile.exit == 2 && !toFile.says("local secret")
			&& toFile.says("the url is neither http nor https"), toFile.all());
		const programAnswer loop = test.ft({"http", site + "/loop"});
		test.check("http stops after 5 redirects and says so", loop.exit == 0 && loop.says("stopped after 5 redirects"),
			loop.output);
	}

	void loginHeaders(testCase& test) {
		const fakeServer server = startSite(test);
		const std::string site = server.url();
		const programOptions sending = {.input = LOGIN_HEADERS};
		const programAnswer elsewhere = test.ft({"http", "--headers", site + "/elsewhere"}, sending);
		test.check("http does not send the login headers on to another site", elsewhere.exit == 0
			&& elsewhere.says("no login, no cookie, 7"), elsewhere.all());
		const programAnswer nearby = test.ft({"http", "--headers", site + "/nearby"}, sending);
		test.check("http keeps the login headers on a redirect within the site", nearby.says("Bearer x, a=b, 7"),
			nearby.all());
		const programAnswer pagedElsewhere = test.ft({"http", "--headers", "--paginate", "2",
			site + "/listed-elsewhere"}, sending);
		test.check("http paginate does not send the login headers to a next page on another site",
			pagedElsewhere.says("no login, no cookie, 7"), pagedElsewhere.all());
		const programAnswer pagedNearby = test.ft({"http", "--headers", "--host", "example.test", "--paginate", "2",
			site + "/listed-nearby"}, sending);
		test.check("http paginate reads a next page on the --host name at the address in the url, login headers and all",
			pagedNearby.says("page 2: 200 OK, 1 item") && pagedNearby.says("Bearer x, a=b, 7"), pagedNearby.all());
	}

	void missingAndHosts(testCase& test) {
		const fakeServer server = startSite(test);
		const std::string site = server.url();
		const programAnswer missing = test.ft({"http", site + "/missing"});
		test.check("http reports a 404 as a result, plainly, exit 0", missing.exit == 0
			&& missing.says("→ 404 Not Found (client error)") && missing.says("not here"), missing.all());
		const programAnswer named = test.ft({"http", "--host", "example.test", site + "/host"});
		test.check("http --host sends that Host header to the address in the url", named.says("host=example.test"),
			named.all());
		const programAnswer toHost = test.ft({"http", "--host", "example.test", site + "/tohost"});
		test.check("http --host follows a redirect to that host name to the same address", toHost.exit == 0
			&& toHost.says("host=example.test") && toHost.says("301 "), toHost.all());
	}

	void methods(testCase& test) {
		const fakeServer server = startSite(test);
		const std::string site = server.url();
		const programAnswer posted = test.ft({"http", "--method", "POST", "--data", "a=1", "--headers", site + "/echo"},
			{.input = "X-Test: yes\n"});
		test.check("http POST sends the body and the headers", posted.exit == 0 && posted.says("POST a=1 yes"), posted.all());
		test.check("http warns that a POST is a write", posted.says("POST is a write"), posted.output);
		const programAnswer bodyAlone = test.ft({"http", "--data", "a=1", site + "/echo"});
		test.check("http refuses a body without an explicit method", bodyAlone.exit == 1 && bodyAlone.complains("method"),
			bodyAlone.errors);
		const programAnswer unknown = test.ft({"http", "--method", "FETCH", site + "/json"});
		test.check("http refuses an unknown method", unknown.exit == 1 && unknown.complains("FETCH"), unknown.errors);
		const programAnswer ftp = test.ft({"http", "ftp://example.test/file"});
		test.check("http refuses a url that is not http or https", ftp.exit == 1 && ftp.complains("ftp://example.test/file"),
			ftp.errors);
		const programAnswer noColon = test.ft({"http", "--headers", site + "/json"}, {.input = "no colon here\n"});
		test.check("http refuses a header without a colon", noColon.exit == 1 && noColon.complains("no colon here"),
			noColon.errors);
		const programAnswer tooLong = test.ft({"http", "--timeout", "500", site + "/json"});
		test.check("http refuses a timeout over 120 seconds", tooLong.exit == 1 && tooLong.complains("120"), tooLong.errors);
		const programAnswer head = test.ft({"http", "--method", "HEAD", site + "/json"});
		test.check("http HEAD answers with the status and headers alone", head.exit == 0
			&& text::startsWith(head.output, "HEAD ") && head.says("200 OK") && !head.says("name"), head.output);
		const programAnswer binary = test.ft({"http", site + "/binary"});
		test.check("http does not print a binary body", binary.exit == 0 && binary.says("binary")
			&& !binary.says(std::string_view("\0", 1)), binary.output);
	}

	void saving(testCase& test) {
		const fakeServer server = startSite(test);
		const std::string site = server.url();
		const std::string saved = test.pathOf("saved.html");
		// From another folder, as ft names a file under the current one by its relative path.
		const programOptions elsewhere = {.folder = "/"};
		const programAnswer whole = test.ft({"http", "--save", saved, site + "/page"}, elsewhere);
		test.check("http --save writes the whole body and says where and how big", whole.exit == 0
			&& text::countOf(test.read(saved), "<p>lorem") == 500 && whole.says("saved to " + saved), whole.all());
		const programAnswer refused = test.ft({"http", "--save", saved, site + "/json"}, elsewhere);
		test.check("http --save refuses to overwrite a file", refused.exit == 1 && refused.complains("force")
			&& text::contains(test.read(saved), "<p>lorem"), refused.errors);
		const programAnswer forced = test.ft({"http", "--save", saved, "--force", site + "/json"}, elsewhere);
		test.check("http --save --force overwrites it", forced.exit == 0
			&& text::contains(test.read(saved), "\"name\":\"ft\""), forced.all());
	}

	void unreachable(testCase& test) {
		const loopbackSocket closed({.listens = false});
		const programAnswer refused = test.ft({"http", "http://" + closed.place() + "/"});
		test.check("http answers a refused connection with one sentence, exit 2", refused.exit == 2 && isOneLine(refused)
			&& refused.says("no response") && refused.says("refused"), refused.all());
		const programAnswer unnamed = test.ft({"http", "http://no-such-host.invalid/"});
		test.check("http answers a name that does not resolve with one sentence, exit 2", unnamed.exit == 2
			&& unnamed.says("no-such-host.invalid") && unnamed.says("resolve"), unnamed.all());

		constexpr double SOON_SECONDS = 20;
		const fakeServer server = startSite(test);
		const programAnswer slow = test.ft({"http", "--timeout", "1", server.url() + "/slow"});
		test.check("http answers a timeout with one sentence, exit 2", slow.exit == 2 && slow.says("timed out after 1 s")
			&& slow.seconds < SOON_SECONDS, slow.all());
	}

	// A TLS server with a self-signed certificate, like a dev vhost's: host skips the certificate
	// check for the name it pins and says so; without host the check stands and fails.
	void selfSigned(testCase& test) {
		test.write("tls.pem", testCertificate({.commonName = "example.test", .days = 1}).withKey());
		const fakeServer server = fakeServer::web([](const webRequest& request) -> webReply {
			return {.headers = {{"Content-Type", "text/plain"}}, .body = "tls host=" + request.header("Host")};
		}, test.pathOf("tls.pem"));
		test.check("http TLS test server starts", listeningPorts::takesConnections(server.portText()),
			"port " + server.portText());
		const programAnswer pinned = test.ft({"http", "--host", "example.test", server.url() + "/"});
		test.check("http --host reaches a self-signed https vhost and says the certificate went unchecked", pinned.exit == 0
			&& pinned.says("tls host=example.test") && pinned.says("was not checked"), pinned.all());
		const programAnswer checked = test.ft({"http", server.url() + "/"});
		test.check("http checks the certificate when host pins nothing", checked.exit == 2 && checked.says("did not verify"),
			checked.all());
	}

	// An API answer of a few KB is read whole in one call: each object that fits in a line is one line,
	// so the default JSON limit holds sixteen services where pretty-printing cut it at four.
	void longJson(testCase& test) {
		const fakeServer server = startSite(test);
		const programAnswer shown = test.ft({"http", server.url() + "/services"});
		const long long rows = regex::count(R"(~^        \{"name":"svc-\d\d","version":"[\d.]+","healthy":(true|false),)"
			R"("owner":"team-svc-\d\d","endpoints":\[.*\]\},?$~m)", shown.output);
		test.check("http shows a JSON body one object per line when the object fits a line", shown.exit == 0 && rows == 16
			&& shown.says("\n    \"version\": \"2.0.0\",\n"), shown.output);
		test.check("http shows a JSON body of a few KB whole by default", !shown.says("more bytes") && shown.says("svc-15"),
			shown.output);
		test.check("http states the length of an array split over lines", shown.says("\"services\": [ (16 items)"),
			shown.output);
	}

	const testGroup GROUP("unit", {{"http and wait for it", waiting}, {"http of a small JSON answer", smallJson},
		{"http of a large page", largePage}, {"http redirects", redirects}, {"http login headers", loginHeaders},
		{"http of a missing page and by host", missingAndHosts}, {"http methods and refusals", methods},
		{"http save", saving}, {"http without an answer", unreachable}, {"http of a self-signed site", selfSigned},
		{"http of a long JSON answer", longJson}});
}
