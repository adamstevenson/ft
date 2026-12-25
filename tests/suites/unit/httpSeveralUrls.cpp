// ft http over several answers: the pages paginate follows, and a list of urls in one call.
#include "httpSite.h"
#include "regex.h"
#include "testCase.h"

namespace {
	// paginate follows Link rel="next" through three pages of 15, 15 and 12 items under data.
	void pages(testCase& test) {
		const fakeServer server = httpSite::start("/none");
		const std::string items = server.url() + "/items";
		const programAnswer all = test.ft({"http", "--paginate", "10", items});
		test.check("http paginate follows Link rel=next and counts the pages and their items", all.exit == 0
			&& text::startsWith(all.output, "GET " + items + " → 3 pages, 42 items in data[*] (15 + 15 + 12), all 200 OK"),
			all.all());
		test.check("http paginate gives a row per page with its count",
			all.says("page 2: 200 OK, 15 items  " + items + "?page=2")
			&& all.says("page 3: 200 OK, 12 items  " + items + "?page=3") && all.says("{\"id\":312}"), all.output);
		const programAnswer capped = test.ft({"http", "--paginate", "2", items});
		test.check("http paginate stops at its cap and names the next page", capped.exit == 0
			&& capped.says("2 pages, 30 items") && capped.says("note: stopped at paginate=2 pages; the last one links to "
				+ items + "?page=3, so raise paginate (at most 100) for more"), capped.all());
		const programAnswer lowered = test.ft({"http", "--paginate", "200", items});
		test.check("http paginate over the most is lowered to it, saying so", lowered.exit == 0
			&& lowered.says("3 pages, 42 items")
			&& lowered.says("note: paginate was lowered from 200 to 100, the most it takes"),
			lowered.all());
	}

	// Several urls in one call: a verdict over them all, then one line per url, or with a body asked for
	// each answer whole under its own first line.
	void rowEach(testCase& test) {
		const fakeServer server = httpSite::start("/none");
		const loopbackSocket closed({.listens = false});
		const std::string site = server.url();
		const std::string sitePattern = regex::quoted(site);
		const std::string refusedRow = "~^GET http://" + regex::quoted(closed.place()) + "/ → no response: .*refused~m";
		const std::string refusedUrl = "http://" + closed.place() + "/";

		const programAnswer run = test.ft({"http", site + "/json", site + "/missing", refusedUrl});
		const auto tallied = regex::first("~^3 requests: 200 OK \\((\\d+) body bytes\\), 404 Not Found \\(client error, "
			"(\\d+) body bytes\\), 1 with no response\\n~", run.output);
		test.check("http takes several urls and opens with a verdict over them", run.exit == 0 && tallied, run.all());
		const auto row = regex::first("~^GET " + sitePattern + "/json → 200 OK in \\d+ ms, body (\\d+) bytes \\(measured\\), "
			"application/json \\| (?:x-[a-z-]+: [^;|]+; )*x-app-version: 2\\.4\\.1(?: \\| served here by: [^\\n]*)?$~m",
			run.output);
		test.check("http gives several urls one line each: status, time, measured body bytes, type and the X-* headers, "
			"no body",
			row && tallied && (*row)[1] == (*tallied)[1]
			&& regex::matches("~^GET " + sitePattern + "/missing → 404 Not Found \\(client error\\) in \\d+ ms, body~m",
				run.output) && !run.says("{\"name\":\"ft\"") && regex::matches(refusedRow, run.output), run.output);
		test.check("http with several urls closes with one short note naming max_body for bodies, not show_headers",
			regex::matches("~\\nnote: no bodies; max_body=N prints them\\n$~", run.output) && !run.says("show_headers"),
			run.output);

		const programAnswer bodies = test.ft({"http", "--max-body", "2000", site + "/json", site + "/missing", refusedUrl});
		test.check("http with max_body answers each url whole under its own summary line, the failure in its sentence",
			regex::matches("~^GET " + sitePattern + "/json → 200 OK in \\d+ ms~m", bodies.output)
			&& bodies.says("{\"name\":\"ft\"")
			&& regex::matches("~^GET " + sitePattern + "/missing → 404 Not Found~m", bodies.output)
			&& bodies.says("not here") && regex::matches(refusedRow, bodies.output), bodies.output);
	}

	void rowsWithHeaders(testCase& test) {
		const fakeServer server = httpSite::start("/none");
		const loopbackSocket closed({.listens = false});
		const std::string site = server.url();
		const std::string sitePattern = regex::quoted(site);
		const programAnswer run = test.ft({"http", "--show-headers", site + "/json", site + "/missing",
			"http://" + closed.place() + "/"});
		test.check("http show_headers with several urls puts each answer's headers under its row, with no body or timing "
			"line", run.exit == 0
			&& regex::matches("~^GET " + sitePattern + "/json → 200 OK in \\d+ ms, body \\d+ bytes \\(measured\\), "
				"application/json(?: \\| served here by: [^\\n]*)?\\n(  [a-z0-9-]+: [^\\n]*\\n)*  content-type: application/json~m",
				run.output)
			&& !run.says("{\"name\":\"ft\"") && !run.says("not here") && !run.says("timing ms") && !run.says("headers:")
			&& regex::matches("~^GET http://" + regex::quoted(closed.place()) + "/ → no response~m", run.output), run.output);
		test.check("http show_headers rows leave the X-* headers to the lines under them, said once",
			regex::matches("~^  x-app-version: 2\\.4\\.1$~m", run.output) && !run.says(" | x-app-version")
			&& run.says("note: no bodies; max_body=N prints them"), run.output);
		const programAnswer bare = test.ft({"http", "--raw", "--max-body", "0", site + "/json", site + "/missing"});
		test.check("http with several urls and max_body=0 or raw stays a row each, with no note", bare.exit == 0
			&& text::countOf(text::trim(bare.output), "\n") == 2 && !bare.says("note:"), bare.output);
	}

	void manyUrls(testCase& test) {
		const fakeServer server = httpSite::start("/none");
		const std::string site = server.url();
		Strings asking = {"http"};
		for(int index = 0; index < 10; index++) asking.push_back(site + "/json?n=" + std::to_string(index));
		const programAnswer ten = test.ft(asking);
		test.check("http with ten urls answers in about ten lines", ten.exit == 0
			&& text::countOf(text::trim(ten.output), "\n") <= 12
			&& text::countOf(ten.output, "x-app-version: 2.4.1") == 10, ten.output);

		const programAnswer mixed = test.ft({"http", site + "/old", site + "/json", site + "/missing",
			site + "/missing?again"});
		const auto row = regex::first("~^GET " + regex::quoted(site) + "/old → 302→200 OK in \\d+ ms, body (\\d+) bytes "
			"\\(measured\\), application/json~m", mixed.output);
		test.check("http rows give the redirect chain compactly, then the final status, exact bytes and type",
			row && !mixed.says("\"name\":\"ft\""), mixed.all());
		const auto tallied = regex::first("~^4 requests: 2× 200 OK \\((\\d+) body bytes\\), 2× 404 Not Found "
			"\\(client error, (\\d+) body bytes\\)$~m", mixed.output);
		test.check("http totals the requests by final status with the summed exact body bytes of each",
			tallied && row && text::toInteger((*tallied)[1]) == 2 * text::toInteger((*row)[1]), mixed.output);
	}

	void refusals(testCase& test) {
		const loopbackSocket closed({.listens = false});
		const std::string site = "http://" + closed.place();
		const programAnswer silent = test.ft({"http", site + "/a", site + "/b"});
		test.check("http with no answer from any url is one sentence, exit 2", silent.exit == 2
			&& !text::contains(text::trim(silent.output), "\n")
			&& text::startsWith(silent.output, "no response from any of 2 urls"), silent.all());
		const programAnswer compared = test.ft({"http", "--compare", site, site + "/json", site + "/page"});
		test.check("http refuses compare with several urls", compared.exit == 1 && compared.complains("one url"),
			compared.errors);
	}

	const testGroup GROUP("unit", {{"http paginate", pages}, {"http of several urls", rowEach},
		{"http headers of several urls", rowsWithHeaders}, {"http of many urls", manyUrls}, {"http refused urls", refusals}});
}
