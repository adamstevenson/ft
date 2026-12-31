#include "argParser.h"
#include "commands.h"
#include "credentialHeaders.h"
#include "editGuards.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "fullProgram.h"
#include "givenPath.h"
#include "httpClient.h"
#include "httpComparison.h"
#include "httpPagination.h"
#include "httpReport.h"
#include "linkChain.h"
#include "newFileMode.h"
#include "overwrittenFile.h"
#include "process.h"
#include "regex.h"
#include "replacedFile.h"
#include "shownPath.h"
#include "urlParts.h"
#include "wording.h"

#include <algorithm>
#include <cerrno>

const Strings httpClient::WRITE_METHODS = {"POST", "PUT", "PATCH", "DELETE"};

namespace {
	constexpr long long DEFAULT_TIMEOUT = 15;
	constexpr long long MAX_TIMEOUT = 120;
	constexpr long long DEFAULT_MAX_BODY = 2000;
	// JSON is laid out an object to a line, so the same bytes hold more of it: an API answer of a few KB whole.
	constexpr long long DEFAULT_MAX_JSON = 4000;
	const Strings READ_METHODS = {"GET", "HEAD", "OPTIONS"};
	const std::string SCHEME = "~^[a-z][a-z0-9+.-]*://~i";
	const std::string HEADER = "~^[^\\s:]+:~";
	const std::string HEADER_WITHOUT_HOST = "~^host:$~i";
	// What ends the host in a url, or stands before it.
	const std::string NOT_IN_HOST = "~[/?#@\\s]~";
	constexpr mode_t NEW_FILE_MODE = 0666;

	// What one of several urls got: an answer, or the sentence that says why there is none.
	struct urlOutcome {
		std::optional<httpReport> answer;
		std::string failure;
	};

	class httpCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// Each url with no scheme put after base_url, so the paths a manifest lists are fetched as they are piped, or read
	// as http when base_url is not given and it starts with a host; a whole url as it came.
	Strings absoluteUrls(const Strings& urls, const std::string& givenBase) {
		const std::string baseUrl = urlText::withScheme(givenBase);
		Strings absolute;
		for(const std::string& url : urls) {
			if(regex::matches(SCHEME, url)) {
				absolute.push_back(url);
			} else if(baseUrl.empty()) {
				absolute.push_back(urlText::withScheme(url));
			} else {
				absolute.push_back(text::trimRight(baseUrl, "/") + "/" + text::trimLeft(url, "/"));
			}
		}
		return absolute;
	}

	void requireWebUrl(const std::string& url) {
		const std::optional<urlParts> parts = urlParts::of(url);
		const std::string scheme = text::lower(parts.value_or(urlParts()).scheme);
		if(scheme != "http" && scheme != "https") fail("'" + url + "' is not an http:// or https:// URL");
	}

	std::string methodOf(const flagValues& flags) {
		const std::string method = text::upper(flags.text("--method", "GET"));
		if(text::isOneOf(method, READ_METHODS) || text::isOneOf(method, httpClient::WRITE_METHODS)) return method;
		fail("unknown method '" + method + "'; ft http sends " + text::join(", ", READ_METHODS) + ", "
			+ text::join(", ", httpClient::WRITE_METHODS));
	}

	// --headers reads one "Name: value" per stdin line, the way grep --queries reads its patterns.
	Strings requestHeaders(const flagValues& flags) {
		if(!flags.has("--headers")) return {};
		Strings headers;
		for(const std::string& line : text::split("\n", console::input())) {
			const std::string header = text::trim(line);
			if(header.empty()) continue;
			if(!regex::matches(HEADER, header)) fail("header '" + header + "' needs the form 'Name: value'");
			if(regex::matches(HEADER_WITHOUT_HOST, header)) fail("header '" + header + "' names no host");
			headers.push_back(header);
		}
		return headers;
	}

	std::string hostOf(const flagValues& flags) {
		if(!flags.has("--host")) return "";
		const std::string host = text::trim(flags.text("--host"));
		if(regex::matches(NOT_IN_HOST, host) || !urlParts::of("http://" + host)) {
			fail("host '" + host + "' is not a host name");
		}
		return host;
	}

	long long timeoutOf(const flagValues& flags) {
		const long long timeout = flags.integer("--timeout", DEFAULT_TIMEOUT);
		if(timeout < 1 || timeout > MAX_TIMEOUT) {
			fail("timeout must be 1 to " + std::to_string(MAX_TIMEOUT) + " seconds; got " + std::to_string(timeout));
		}
		return timeout;
	}

	httpRequest requestOf(const flagValues& flags, const std::string& url, const Strings& headers) {
		requireWebUrl(url);
		httpRequest request;
		request.url = url;
		request.method = methodOf(flags);
		request.headers = headers;
		request.data = flags.text("--data");
		if(!request.data.empty() && !text::isOneOf(request.method, httpClient::WRITE_METHODS)) {
			fail("data is a request body, sent only with an explicit write method (POST, PUT, PATCH or DELETE); the"
				" method is " + request.method);
		}
		request.host = hostOf(flags);
		if(!request.host.empty() && std::any_of(headers.begin(), headers.end(), credentialHeaders::isHost)) {
			fail("host is the Host header, and headers holds one too; give one of the two");
		}
		request.timeout = static_cast<double>(timeoutOf(flags));
		request.follow = !flags.has("--no-follow");
		return request;
	}

	httpDisplay displayOf(const flagValues& flags) {
		httpDisplay display;
		display.maxBody = static_cast<std::size_t>(std::max(0LL, flags.integer("--max-body", DEFAULT_MAX_BODY)));
		display.maxJson = static_cast<std::size_t>(std::max(0LL, flags.integer("--max-body", DEFAULT_MAX_JSON)));
		display.raw = flags.has("--raw");
		display.allHeaders = flags.has("--show-headers");
		return display;
	}

	// The same path under the compare base, sent without host, which belongs to the url's address.
	httpRequest comparedRequest(httpRequest request, const flagValues& flags) {
		const std::string base = text::trimRight(urlText::withScheme(text::trim(flags.text("--compare"))), "/");
		requireWebUrl(base);
		if(base.find_first_of("?#") != text::npos) {
			fail("compare puts the path of the url after its base, and '" + base + "' has a ? or #; give it without");
		}
		if(!text::isOneOf(request.method, READ_METHODS)) {
			fail("compare sends the request twice, once to each base, so it takes GET, HEAD or OPTIONS, not "
				+ request.method);
		}
		if(flags.has("--save")) fail("save keeps one body and compare fetches two; use one or the other");
		std::string path = urlText::afterHost(request.url);
		if(!text::startsWith(path, "/")) path = "/" + path;
		request.url = base + path;
		request.host = "";
		std::erase_if(request.headers, credentialHeaders::isHost);
		return request;
	}

	int compare(const httpRequest& requestA, const httpRequest& requestB) {
		httpExchange exchangeA = httpClient::send(requestA);
		httpExchange exchangeB = httpClient::send(requestB);
		Strings failures;
		if(!exchangeA.failure.empty()) failures.push_back("A: " + httpReport::failureSentence(requestA, exchangeA));
		if(!exchangeB.failure.empty()) failures.push_back("B: " + httpReport::failureSentence(requestB, exchangeB));
		if(!failures.empty()) return ftReport::noResult(text::join("; ", failures));
		const httpComparison comparison(httpReport(requestA, std::move(exchangeA), httpDisplay()),
			httpReport(requestB, std::move(exchangeB), httpDisplay()));
		comparison.write();
		return FT_OK;
	}

	// The url and the pages its Link headers chain to, GET only, each read like the first.
	int paginate(const httpRequest& request, const flagValues& flags) {
		for(const std::string name : {"compare", "save"}) {
			if(flags.has("--" + name)) fail("paginate reads a chain of pages, so it does not go with " + name);
		}
		if(request.method != "GET") fail("paginate follows pages with GET, not " + request.method);
		const long long most = positiveNumber::loweredTo(flags.text("--paginate"), "paginate",
			httpPagination::MAX_PAGES);
		return httpPagination(request, displayOf(flags)).read(static_cast<std::size_t>(most));
	}

	std::string savePathOf(const flagValues& flags, const std::string& method) {
		if(!flags.has("--save")) return "";
		if(method == "HEAD") fail("save keeps the body, and an answer to HEAD has none; use GET");
		const std::string path = flags.text("--save");
		givenPath::requireCreatable(path);
		if(files::exists(path) && !flags.has("--force")) fail(path + " already exists; force (--force) overwrites it");
		editGuards::requireWritable(path);
		const linkChain chain = linkChain::of(path);
		if(chain.loops() || chain.isHidden()) fail("cannot save to " + path + ", which " + chain.deadEndText());
		const std::string folder = files::folderOf(path);
		if(!files::isFolder(folder)) fail("cannot save to " + path + ": " + folder + " is not a directory");
		return path;
	}

	// Where a file made at the path comes to lie: a link to one that is not there yet stays a link.
	std::string newPlaceOf(const std::string& path) {
		return linkChain::of(path).finalPath();
	}

	// Each of these answers why the body is not in place, '' once it is. This one never replaces a file, as one may
	// have appeared since the request was sent.
	std::string failureToCreate(const std::string& body, const std::string& path) {
		replacementFile whole(newPlaceOf(path), standingFile::refused);
		if(whole.path().empty() || !whole.append(body)) return files::lastProblem();
		if(whole.install(newFileMode::allowed(NEW_FILE_MODE))) return "";
		if(errno == EEXIST) return "another program made the file meanwhile; force (--force) overwrites it";
		return files::lastProblem();
	}

	std::string failureToOverwrite(const std::string& body, const std::string& path) {
		const overwrittenFile::outcome reached = overwrittenFile::write(path, body);
		if(reached == overwrittenFile::outcome::WRITTEN) return "";
		if(reached == overwrittenFile::outcome::KEPT) return files::lastProblem() + "; it keeps its old content";
		return files::lastProblem() + "; the file is incomplete now";
	}

	// A file that is there stays until the new one is whole. A device or a pipe is written to, and so is a file in a
	// folder closed to the user.
	std::string failureToReplace(const std::string& body, const std::string& path) {
		if(!files::exists(path)) return failureToCreate(body, path);
		const std::string target = linkChain::followed(path);
		if(!files::isFile(target)) {
			if(files::write(path, body)) return "";
			return files::lastProblem();
		}
		if(!files::isWritable(files::folderOf(target))) return failureToOverwrite(body, target);
		const replacedFile old(target);
		// It went away just now.
		if(!old.exists()) return failureToCreate(body, path);
		replacementFile whole(target);
		if(whole.path().empty() || !whole.append(body)) return files::lastProblem();
		// A file mounted by itself, or one of another user in a folder as /tmp, can only be written to.
		if(!old.giveWayTo(whole, old.mode())) return failureToOverwrite(body, target);
		const std::string note = old.changeNote();
		if(!note.empty()) ftReport::note(note);
		return "";
	}

	std::string failureToPlace(const std::string& body, const std::string& path, const flagValues& flags) {
		if(flags.has("--force")) return failureToReplace(body, path);
		return failureToCreate(body, path);
	}

	void save(const std::string& path, const httpReport& report, const flagValues& flags) {
		if(!report.cut().empty()) fail("the body was not saved to " + path + ", as the answer broke off");
		const std::string& body = report.finalBody();
		const std::string failure = failureToPlace(body, path, flags);
		if(!failure.empty()) fail("could not write the body to " + path + ": " + failure);
		ftReport::note("saved to " + shownPath::of(path) + ", " + byteSize::exact(static_cast<long long>(body.size()))
			+ ", the whole body");
		ftReport::file(path);
	}

	// Said once, after every answer: the header lines name each cookie, and one flag shows the values.
	void noteHiddenCookies() {
		ftReport::note("cookie values are hidden; show_headers shows them");
	}

	// "2× 200 OK (30438 body bytes), 503 Service Unavailable (server error, 120 body bytes), 1 with no response", in
	// the order first seen: each final status with its count and its bodies' exact bytes.
	std::string outcomeTally(const std::vector<urlOutcome>& outcomes) {
		struct statusTally {
			long long count = 0;
			long long bytes = 0;
			std::string kind;
		};
		orderedMap<std::string, statusTally> tallies;
		long long silent = 0;
		for(const urlOutcome& outcome : outcomes) {
			if(!outcome.answer) {
				silent++;
				continue;
			}
			statusTally& tally = tallies[outcome.answer->statusText()];
			tally.count++;
			tally.bytes += static_cast<long long>(outcome.answer->finalBody().size());
			tally.kind = outcome.answer->statusKind();
		}
		Strings parts;
		for(const auto& [status, tally] : tallies) {
			std::string part;
			if(tally.count > 1) part = std::to_string(tally.count) + "× ";
			part += status + " (";
			if(!tally.kind.empty()) part += tally.kind + ", ";
			parts.push_back(part + quantity::of(tally.bytes, "body byte", "body bytes") + ")");
		}
		if(silent > 0) parts.push_back(std::to_string(silent) + " with no response");
		return text::join(", ", parts);
	}

	void writeSections(const std::vector<urlOutcome>& outcomes) {
		bool hidesCookies = false;
		for(const urlOutcome& outcome : outcomes) {
			if(!outcome.answer) {
				ftReport::label("\n" + outcome.failure + "\n");
				continue;
			}
			outcome.answer->writeSection();
			hidesCookies = hidesCookies || outcome.answer->hidesCookies();
		}
		if(hidesCookies) noteHiddenCookies();
	}

	void writeRows(const std::vector<urlOutcome>& outcomes, const flagValues& flags) {
		bool isUnverified = false;
		for(const urlOutcome& outcome : outcomes) {
			std::string line = outcome.failure;
			if(outcome.answer) line = outcome.answer->line();
			ftReport::row(line + "\n", line + "\n");
			if(outcome.answer && flags.has("--show-headers")) ftReport::label(outcome.answer->headerRows());
			isUnverified = isUnverified || (outcome.answer && outcome.answer->wasUnverified());
		}
		if(isUnverified) httpReport::noteUnverified(hostOf(flags));
		if(!flags.has("--max-body")) ftReport::note("no bodies; max_body=N prints them");
	}

	// Several urls, each sent as it would be alone, every refusal before the first is sent: a verdict over them,
	// then a row each, which already gives each body's measured bytes; only a body asked for prints them whole.
	// Measured: an invitation to show_headers drew 4-15 KB of headers, timing lines and bodies from runs that
	// needed the byte counts alone. Exit 2 only when none answered.
	int several(const Strings& urls, const flagValues& flags) {
		const std::string count = std::to_string(urls.size());
		for(const std::string name : {"compare", "save", "paginate"}) {
			if(flags.has("--" + name)) fail(name + " works on one url, and " + count + " were given");
		}
		const Strings headers = requestHeaders(flags);
		std::vector<httpRequest> requests;
		for(const std::string& url : urls) requests.push_back(requestOf(flags, url, headers));
		const httpDisplay display = displayOf(flags);
		std::vector<urlOutcome> outcomes;
		Strings failures;
		for(const httpRequest& request : requests) {
			httpExchange exchange = httpClient::send(request);
			if(exchange.failure.empty()) {
				outcomes.push_back({httpReport(request, std::move(exchange), display), ""});
				continue;
			}
			failures.push_back(httpReport::failureSentence(request, exchange));
			outcomes.push_back({std::nullopt, failures.back()});
		}
		if(failures.size() == outcomes.size()) {
			return ftReport::noResult("no response from any of " + count + " urls: " + text::join("; ", failures));
		}
		ftReport::verdict(count + " requests: " + outcomeTally(outcomes));
		if(flags.integer("--max-body") > 0) {
			writeSections(outcomes);
		} else {
			writeRows(outcomes, flags);
		}
		return FT_OK;
	}
}

commands::Made commands::http() {
	return std::make_unique<httpCommand>();
}

std::string httpCommand::name() const {
	return "http";
}

std::string httpCommand::summary() const {
	return "make one HTTP request: status, redirects, timing and a readable, clipped body";
}

std::string httpCommand::helpText() const {
	return "usage: ft http [flags] <url>...\n\n"
		"Makes one HTTP request and says what happened in its first line: method, url, status,\n"
		"time, size and type. Then the redirect chain, the headers that matter, timing, and the body\n"
		"clipped to --max-body bytes: JSON pretty-printed, HTML as its title and text. --headers\n"
		"reads one 'Name: value' per stdin line. A body is sent only with an explicit write\n"
		"method (POST, PUT, PATCH, DELETE). --compare fetches the same path from a second base\n"
		"as well (host applies to the url only) and lists what differs.\n"
		"Exit 0 for any HTTP response, 4xx and 5xx included, and for one that breaks off, which is\n"
		"shown up to there but not saved; 2 when no response came or its body passes 64MB, with the\n"
		"reason in one sentence; 1 for misuse. Several urls are sent one after another: a verdict\n"
		"over them, then a row each with the status and the measured body bytes; exit 2 only when\n"
		"none answered. --show-headers adds each answer's headers under its row; only a --max-body\n"
		"above 0 prints each answer whole, body included.\n\n"
		+ argParser::optionsHelp(spec());
}

Json httpCommand::spec() const {
	return Json::object({
		{"tool", "http"},
		{"input", nullptr},
		{"primaryList", "urls"},
		{"data", "body text as shown; with compare: field, A, B; with paginate: page, url, status, items"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{url}"})}, {"needs", "httpServer"}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"http://127.0.0.1:1/"})}, {"expect", "noResult"}}),
		})},
		{"description", "HTTP requests (curl -sSL): status, redirects and key headers, then the body clipped "
			"(JSON an object a line, HTML as text); 4xx/5xx are results. urls=[...]: several, a row each "
			"(measured body bytes). curl -i = show_headers; curl -I = method=HEAD; compare=base diffs the same path"
			" there."},
		{"requiredOneOf", Json::list({"url", "urls"})},
		{"params", Json::object({
			{"url", Json::object({{"type", "string"}, {"cli", "positional"}, {"terse", true},
				{"description", "http(s) URL"}})},
			{"urls", Json::object({{"type", "array"}, {"cli", "positional"}, {"terse", true},
				{"description", "Several URLs"}})},
			{"base_url", Json::object({{"type", "string"}, {"cli", "--base-url"}, {"placeholder", "url"},
				{"description", "Prefix for urls with no scheme"}})},
			{"method", Json::object({{"type", "string"}, {"cli", "--method"}, {"placeholder", "verb"}, {"bare", true},
				{"description", "GET (default), HEAD, OPTIONS; POST, PUT, PATCH, DELETE write"}})},
			{"headers", Json::object({{"type", "array"}, {"cli", "stdin"}, {"flag", "--headers"},
				{"description", "Request headers, \"Name: value\""}})},
			{"data", Json::object({{"type", "string"}, {"cli", "--data"}, {"placeholder", "body"},
				{"description", "Body; needs a write method"}})},
			{"host", Json::object({{"type", "string"}, {"cli", "--host"}, {"placeholder", "name"},
				{"description", "Host header (vhost at url's IP)"}})},
			{"timeout", Json::object({{"type", "integer"}, {"cli", "--timeout"}, {"placeholder", "s"},
				{"description", "Seconds (15, max 120)"}})},
			{"no_follow", Json::object({{"type", "boolean"}, {"cli", "--no-follow"},
				{"description", "Show a redirect, not its target"}})},
			{"max_body", Json::object({{"type", "integer"}, {"cli", "--max-body"}, {"placeholder", "bytes"},
				{"description", "Body bytes shown (2000, JSON 4000; 0 none)"}})},
			{"raw", Json::object({{"type", "boolean"}, {"cli", "--raw"}, {"description", "HTML as markup"}})},
			{"show_headers", Json::object({{"type", "boolean"}, {"cli", "--show-headers"},
				{"description", "All headers, cookie values too"}})},
			{"save", Json::object({{"type", "string"}, {"cli", "--save"}, {"placeholder", "path"},
				{"description", "Absolute path for the whole body"}})},
			{"force", Json::object({{"type", "boolean"}, {"cli", "--force"}, {"description", "Let save overwrite"}})},
			{"compare", Json::object({{"type", "string"}, {"cli", "--compare"}, {"placeholder", "base"},
				{"description", "Base URL to diff"}})},
			{"paginate", Json::object({{"type", "integer"}, {"cli", "--paginate"}, {"placeholder", "pages"},
				{"whenTrue", httpPagination::MAX_PAGES},
				{"description",
					"Follow Link rel=next, N pages (max " + std::to_string(httpPagination::MAX_PAGES) + ")"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

// Every refusal comes before the request is sent, so a misused call never reaches the server.
int httpCommand::run(const Strings& arguments) {
	fullProgram::require();
	const auto [flags, given] = argParser::parseSpec(spec(), arguments);
	const Strings urls = absoluteUrls(given, flags.text("--base-url"));
	if(urls.empty()) fail("usage: ft http [flags] <url>...");
	if(urls.size() > 1) return several(urls, flags);
	const httpRequest request = requestOf(flags, urls[0], requestHeaders(flags));
	if(flags.has("--paginate")) return paginate(request, flags);
	const httpDisplay display = displayOf(flags);
	if(flags.has("--compare")) return compare(request, comparedRequest(request, flags));
	const std::string savePath = savePathOf(flags, request.method);
	httpExchange exchange = httpClient::send(request);
	if(!exchange.failure.empty()) return ftReport::noResult(httpReport::failureSentence(request, exchange));
	const httpReport report(request, std::move(exchange), display);
	report.write();
	if(report.hidesCookies()) noteHiddenCookies();
	if(!savePath.empty()) save(savePath, report, flags);
	return FT_OK;
}
