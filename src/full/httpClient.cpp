#include "httpClient.h"

#include "credentialHeaders.h"
#include "dateText.h"
#include "encoding.h"
#include "numbers.h"
#include "punycode.h"
#include "regex.h"
#include "unpackedBody.h"
#include "urlParts.h"
#include "wallClock.h"

#include <algorithm>
#include <curl/curl.h>
#include <memory>

// Sends a request and follows its redirects by hand, so every hop's status, URL and timing is kept.
namespace {
	constexpr std::size_t MAX_REDIRECTS = 5;
	// Past this size the transfer stops: ft http shows a page, it does not download archives.
	constexpr std::size_t MAX_BODY_BYTES = 67108864;
	// Below it are the answers that come before the real one, such as 100 Continue.
	constexpr long LOWEST_FINAL_STATUS = 200;
	const std::string AUTHORITY_HOST = "~^(https?://(?:[^/?#]*@)?)(\\[[^\\]]*\\]|[^/?#:]+)~i";
	const std::string STATUS_LINE = "~^HTTP/\\S+\\s+\\d{3}[ \\t]*(.*)$~";
	const std::string CERTIFICATE_EXPIRY = "Expire date:";
	// A link is written with spaces as they are at times; a curl before 7.78 takes none.
#ifdef CURLU_ALLOW_SPACE
	constexpr unsigned int LINK_FLAGS = CURLU_URLENCODE | CURLU_ALLOW_SPACE;
#else
	constexpr unsigned int LINK_FLAGS = CURLU_URLENCODE;
#endif

	struct releaseHandle {
		void operator()(CURL* handle) const { curl_easy_cleanup(handle); }
	};

	struct releaseList {
		void operator()(curl_slist* list) const { curl_slist_free_all(list); }
	};

	struct releaseUrl {
		void operator()(CURLU* url) const { curl_url_cleanup(url); }
	};

	using curlHandle = std::unique_ptr<CURL, releaseHandle>;
	using curlList = std::unique_ptr<curl_slist, releaseList>;
	using curlUrl = std::unique_ptr<CURLU, releaseUrl>;

	// One request to one url, as a redirect leaves it.
	struct hopCall {
		std::string url;
		std::string method;
		std::string data;
	};

	// Sets up a request and keeps the first refusal, as one that lacks a setting is not to be sent.
	class requestOptions {
	public:
		explicit requestOptions(CURL* handle) : handle(handle) {}

		template<typename Value>
		void set(CURLoption option, Value value) { keep(curl_easy_setopt(handle, option, value)); }

		// curl reads the list as it sends, so it must outlive the request.
		void setList(CURLoption option, curlList& list, const Strings& texts) {
			for(const std::string& text : texts) {
				curl_slist* longer = curl_slist_append(list.get(), text.c_str());
				if(longer == nullptr) return keep(CURLE_OUT_OF_MEMORY);
				// It is the same list from its second text on.
				if(!list) list.reset(longer);
			}
			set(option, list.get());
		}

		// CURLE_OK when every setting was taken.
		CURLcode problem() const { return first; }

	private:
		CURL* handle;
		CURLcode first = CURLE_OK;

		void keep(CURLcode code) {
			if(first == CURLE_OK) first = code;
		}
	};

	// What has arrived of an answer so far.
	struct arrivingAnswer {
		CURL* handle;
		Strings headerLines = {};
		// Made with the first byte of it, as the headers are whole then.
		std::optional<unpackedBody> body = std::nullopt;
	};

	// 0 when no answer came.
	long statusOf(CURL* handle) {
		long status = 0;
		curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
		return status;
	}

	bool isRedirect(long status) {
		return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
	}

	// The callback sees every header block a request produced (a 100 Continue first, say); only the last one belongs
	// to the response. The phrase after its status code is '' under HTTP/2, which sends none.
	void readHeaders(const Strings& lines, httpResponse& response) {
		for(const std::string& line : lines) {
			if(text::startsWith(line, "HTTP/")) {
				response.headers.clear();
				const std::optional<regex::match> status = regex::first(STATUS_LINE, text::trim(line));
				if(status) response.reason = (*status)[1];
				continue;
			}
			const std::size_t colon = line.find(':');
			if(colon == text::npos) continue;
			response.headers.emplace_back(text::lower(text::trim(line.substr(0, colon))),
				text::trim(line.substr(colon + 1)));
		}
	}

	Strings contentEncodings(const Strings& headerLines) {
		httpResponse response;
		readHeaders(headerLines, response);
		Strings encodings;
		for(const auto& [name, value] : response.headers) {
			if(name == "content-encoding") encodings.push_back(value);
		}
		return encodings;
	}

	// curl ends with CURLE_WRITE_ERROR once fewer bytes are taken than it gave. It tells where a redirect leads only at
	// the end of the body, so one that does not unpack is taken to its end there, and dropped.
	std::size_t keepBody(const char* bytes, std::size_t size, std::size_t count, void* answer) {
		arrivingAnswer& arriving = *static_cast<arrivingAnswer*>(answer);
		const std::size_t length = size * count;
		if(length == 0) return 0;
		if(!arriving.body) arriving.body.emplace(contentEncodings(arriving.headerLines), MAX_BODY_BYTES);
		if(arriving.body->take({bytes, length})) return length;
		if(!arriving.body->problem().empty() && isRedirect(statusOf(arriving.handle))) return length;
		return 0;
	}

	std::size_t keepHeader(const char* bytes, std::size_t size, std::size_t count, void* answer) {
		static_cast<arrivingAnswer*>(answer)->headerLines.emplace_back(bytes, size * count);
		return size * count;
	}

	// The url with another host, or as it came when it is none of http.
	std::string withHost(const std::string& url, const std::string& host) {
		const std::optional<regex::match> found = regex::first(AUTHORITY_HOST, url);
		if(!found) return url;
		return (*found)[1] + host + url.substr((*found)[0].size());
	}

	// The host as DNS and servers know it, "xn--mnchen-3ya.de" for "münchen.de": curl converts it only in a locale with
	// such letters. One that has no such form stays as it came, and curl refuses it.
	std::string sentHost(const std::string& host) {
		return punycode::encoded(host).value_or(host);
	}

	// The url as curl gets it. Answers show it as it was written.
	std::string sentUrl(const std::string& url) {
		const std::optional<regex::match> found = regex::first(AUTHORITY_HOST, url);
		if(!found) return url;
		return withHost(url, sentHost((*found)[2]));
	}

	// The one name by which hosts are compared.
	std::string sentName(const std::string& url) {
		return urlText::lowerHost(sentUrl(url));
	}

	std::string hostName(const httpRequest& request) {
		return sentName("http://" + request.host);
	}

	// With a host, the request names that host and curl connects to the url's own address, so the Host header, TLS
	// name check and any redirect back to that host all agree with each other.
	std::string firstUrl(const httpRequest& request) {
		if(request.host.empty()) return request.url;
		return withHost(request.url, urlText::lowerHost("http://" + request.host));
	}

	// A hop is pinned when it goes to the host name that host gives: it reaches the url's address with that Host
	// header, and it skips the certificate check as curl -k would with -H 'Host: x' https://ip/, because the caller
	// chose the machine and a dev vhost's certificate is often self-signed. Every other hop is verified.
	bool isPinned(const httpRequest& request, const std::string& url) {
		return !request.host.empty() && sentName(url) == hostName(request);
	}

	int portOf(const std::string& url) {
		return urlParts::of(url).value_or(urlParts()).portOrDefault();
	}

	// "Name:" tells curl to leave the header out, and "Name;" to send it without a value.
	std::string asCurlTakesIt(const std::string& header) {
		if(!text::endsWith(header, ":") || header.find(':') + 1 < header.size()) return header;
		return header.substr(0, header.size() - 1) + ";";
	}

	// The host is sent with the port it was given with, or none, to the port asked first. A url that leads to another
	// port names the host itself, so curl sends the two.
	Strings headersFor(const httpRequest& request, const std::string& url) {
		Strings headers;
		const std::string callersUrl = sentUrl(firstUrl(request));
		for(const std::string& header : credentialHeaders::sentTo(sentUrl(url), callersUrl, request.headers)) {
			headers.push_back(asCurlTakesIt(header));
		}
		if(isPinned(request, url) && portOf(url) == portOf(request.url)) {
			headers.push_back("Host: " + sentHost(request.host));
		}
		return headers;
	}

	// A server may redirect to file:// or any other scheme curl knows.
	void allowOnlyHttp(requestOptions& options) {
#if LIBCURL_VERSION_NUM >= 0x075500
		options.set(CURLOPT_PROTOCOLS_STR, "http,https");
#else
		options.set(CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
	}

	bool isTooLarge(CURLcode code) {
		return code == CURLE_FILESIZE_EXCEEDED || code == CURLE_WRITE_ERROR;
	}

	// curl has one code for a scheme it may not ask and for an answer that has no status line.
	std::string unsupportedReason(const std::string& message, const std::string& url) {
		if(!urlText::isWeb(url)) return "the url is neither http nor https";
		if(text::contains(message, "HTTP/0.9")) return "what answers on that port does not speak HTTP";
		return "the request failed";
	}

	std::string hostOf(const std::string& url) {
		return urlParts::of(url).value_or(urlParts()).host;
	}

	std::string failureReason(CURLcode code, std::string message, const httpRequest& request, const std::string& url) {
		std::string reason = "the request failed";
		if(code == CURLE_URL_MALFORMAT && !encoding::isAscii(sentHost(hostOf(url)))) {
			reason = "the host name " + hostOf(url) + " has no xn-- form: it is too long, not UTF-8 or has a capital"
				" outside ASCII, which has to be a small letter";
		}
		if(code == CURLE_UNSUPPORTED_PROTOCOL) reason = unsupportedReason(message, url);
		if(code == CURLE_COULDNT_CONNECT) reason = "the connection was refused or could not be made";
		if(code == CURLE_GOT_NOTHING) reason = "the server closed the connection without answering";
		if(code == CURLE_RECV_ERROR) reason = "the connection broke while the answer arrived";
		if(code == CURLE_PARTIAL_FILE) reason = "the server closed the connection before the end of the body";
		if(isTooLarge(code)) reason = "the body passed 64MB, the most ft http reads; curl -o suits a download";
		if(code == CURLE_SSL_CONNECT_ERROR) reason = "the TLS handshake failed";
		if(code == CURLE_PEER_FAILED_VERIFICATION) reason = "the TLS certificate did not verify";
		if(code == CURLE_OPERATION_TIMEDOUT) {
			reason = "it timed out after " + numbers::shown(request.timeout) + " s";
		}
		if(code == CURLE_COULDNT_RESOLVE_HOST) {
			std::string unresolved = hostOf(url);
			// curl looks up the url's own host then, and its message names the other one.
			if(isPinned(request, url)) {
				unresolved = hostOf(request.url);
				message = curl_easy_strerror(code);
			}
			reason = "the host name " + unresolved + " did not resolve";
		}
		return reason + " (curl error " + std::to_string(code) + ": " + message + ")";
	}

	long long millisecondsOf(CURL* handle, CURLINFO step) {
		curl_off_t microseconds = 0;
		curl_easy_getinfo(handle, step, &microseconds);
		return (microseconds + 500) / 1000;
	}

	std::string textOf(CURL* handle, CURLINFO fact) {
		const char* text = nullptr;
		curl_easy_getinfo(handle, fact, &text);
		if(text == nullptr) return "";
		return text;
	}

	// When the server's certificate stops being valid, from what curl read in the handshake; 0 for plain http.
	long long certificateExpiry(CURL* handle) {
		curl_certinfo* certificates = nullptr;
		curl_easy_getinfo(handle, CURLINFO_CERTINFO, &certificates);
		if(certificates == nullptr || certificates->num_of_certs == 0) return 0;
		for(const curl_slist* line = certificates->certinfo[0]; line != nullptr; line = line->next) {
			const std::string fact = line->data;
			if(text::startsWith(fact, CERTIFICATE_EXPIRY)) {
				return dateText::epochOf(fact.substr(CERTIFICATE_EXPIRY.size())).value_or(0);
			}
		}
		return 0;
	}

	// Where a redirect leads, which curl tells by the host it was sent to: the page's own host stays as the page's url
	// writes it.
	std::string nextUrl(CURL* handle, const std::string& pageUrl) {
		const std::string next = textOf(handle, CURLINFO_REDIRECT_URL);
		if(sentUrl(pageUrl) == pageUrl || sentName(next) != sentName(pageUrl)) return next;
		return withHost(next, hostOf(pageUrl));
	}

	void readAnswer(CURL* handle, const Strings& headerLines, bool pinned, httpResponse& response) {
		const long status = statusOf(handle);
		response.status = static_cast<int>(status);
		readHeaders(headerLines, response);
		response.timing.dns = millisecondsOf(handle, CURLINFO_NAMELOOKUP_TIME_T);
		response.timing.connect = millisecondsOf(handle, CURLINFO_CONNECT_TIME_T);
		response.timing.tls = millisecondsOf(handle, CURLINFO_APPCONNECT_TIME_T);
		response.timing.firstByte = millisecondsOf(handle, CURLINFO_STARTTRANSFER_TIME_T);
		response.timing.total = millisecondsOf(handle, CURLINFO_TOTAL_TIME_T);
		if(isRedirect(status)) response.next = nextUrl(handle, response.url);
		response.unverified = pinned && text::startsWith(text::lower(response.url), "https:");
		response.address = textOf(handle, CURLINFO_PRIMARY_IP);
		long port = 0;
		curl_easy_getinfo(handle, CURLINFO_PRIMARY_PORT, &port);
		response.port = static_cast<int>(port);
		if(!pinned) response.certificateExpires = certificateExpiry(handle);
	}

	struct hopResult {
		httpResponse response;
		std::string failure;
	};

	// Why the body does not unpack, '' for one that does or that there is none of.
	std::string unpackingProblem(arrivingAnswer& answer, CURLcode code) {
		if(!answer.body) return "";
		if(code == CURLE_OK) answer.body->finish();
		return answer.body->problem();
	}

	hopResult perform(CURL* handle, const httpRequest& request, const hopCall& call, double deadline) {
		curl_easy_reset(handle);
		const bool pinned = isPinned(request, call.url);
		// curl's --connect-to: any port of the host name goes to the same port at the url's address.
		Strings connectTo;
		if(!request.host.empty()) connectTo.push_back(hostName(request) + "::" + sentName(request.url) + ":");
		curlList headerList;
		curlList connectList;
		const long checksPeer = !pinned;
		hopResult hop;
		arrivingAnswer answer = {.handle = handle};
		char problem[CURL_ERROR_SIZE] = "";
		requestOptions options(handle);
		options.set(CURLOPT_ERRORBUFFER, static_cast<char*>(problem));
		options.set(CURLOPT_NOSIGNAL, 1L);
		allowOnlyHttp(options);
		options.set(CURLOPT_URL, sentUrl(call.url).c_str());
		options.set(CURLOPT_CUSTOMREQUEST, call.method.c_str());
		options.set(CURLOPT_NOBODY, static_cast<long>(call.method == "HEAD"));
		options.set(CURLOPT_TIMEOUT_MS, std::max(1L,
			static_cast<long>((deadline - wallClock::preciseNow()) * 1000)));
		options.setList(CURLOPT_HTTPHEADER, headerList, headersFor(request, call.url));
		options.set(CURLOPT_SSL_VERIFYPEER, checksPeer);
		// 2 checks the certificate's name.
		options.set(CURLOPT_SSL_VERIFYHOST, checksPeer * 2);
		options.setList(CURLOPT_CONNECT_TO, connectList, connectTo);
		// It holds the size announced against the limit, and the answer to HEAD announces a body it does not have.
		if(call.method != "HEAD") options.set(CURLOPT_MAXFILESIZE, static_cast<long>(MAX_BODY_BYTES));
		options.set(CURLOPT_ACCEPT_ENCODING, "gzip, deflate, br, zstd");
		// curl does not say when a compressed body ends too early, so unpackedBody unpacks it.
		options.set(CURLOPT_HTTP_CONTENT_DECODING, 0L);
		// Not every TLS library has it, and the answer is then only without the day its certificate ends.
		curl_easy_setopt(handle, CURLOPT_CERTINFO, 1L);
		options.set(CURLOPT_USERAGENT, "ft-http");
		options.set(CURLOPT_HEADERFUNCTION, keepHeader);
		options.set(CURLOPT_HEADERDATA, &answer);
		options.set(CURLOPT_WRITEFUNCTION, keepBody);
		options.set(CURLOPT_WRITEDATA, &answer);
		if(text::isOneOf(call.method, httpClient::WRITE_METHODS)) {
			options.set(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(call.data.size()));
			options.set(CURLOPT_POSTFIELDS, call.data.c_str());
		}
		if(options.problem() != CURLE_OK) {
			hop.failure = std::string("the request could not be set up: ") + curl_easy_strerror(options.problem());
			return hop;
		}
		const CURLcode code = curl_easy_perform(handle);
		hop.response.cut = unpackingProblem(answer, code);
		if(code != CURLE_OK && hop.response.cut.empty()) {
			std::string message = problem;
			if(message.empty()) message = curl_easy_strerror(code);
			const std::string reason = failureReason(code, message, request, call.url);
			if(isTooLarge(code) || statusOf(handle) < LOWEST_FINAL_STATUS) {
				hop.failure = reason;
				return hop;
			}
			hop.response.cut = reason;
		}
		if(answer.body) {
			hop.response.unreadEncoding = answer.body->unreadEncoding();
			hop.response.body = answer.body->release();
		}
		hop.response.url = call.url;
		readAnswer(handle, answer.headerLines, pinned, hop.response);
		return hop;
	}

	// '' for a part the url does not have.
	std::string partOf(CURLU* url, CURLUPart part) {
		char* held = nullptr;
		if(curl_url_get(url, part, &held, 0) != CURLUE_OK) return "";
		std::string text = held;
		curl_free(held);
		return text;
	}

	// The url, with the login of the page that leads there where it is of the page's origin and names none.
	std::string withLoginOf(const std::string& pageUrl, const std::string& url) {
		const urlParts page = urlParts::of(pageUrl).value_or(urlParts());
		if(page.user.empty() && page.password.empty()) return url;
		if(!credentialHeaders::isSameOrigin(sentUrl(url), sentUrl(pageUrl))) return url;
		const curlUrl whole(curl_url());
		if(curl_url_set(whole.get(), CURLUPART_URL, url.c_str(), LINK_FLAGS) != CURLUE_OK) return url;
		const std::string ownLogin = partOf(whole.get(), CURLUPART_USER) + partOf(whole.get(), CURLUPART_PASSWORD);
		if(!ownLogin.empty()) return url;
		if(curl_url_set(whole.get(), CURLUPART_USER, page.user.c_str(), 0) != CURLUE_OK) return url;
		if(curl_url_set(whole.get(), CURLUPART_PASSWORD, page.password.c_str(), 0) != CURLUE_OK) return url;
		return partOf(whole.get(), CURLUPART_URL);
	}

	// What a browser does: 303 always becomes a GET, and so does a POST answered with 301 or 302.
	hopCall redirected(hopCall call, const httpResponse& response) {
		call.url = withLoginOf(call.url, response.next);
		const bool becomesGet = response.status == 303 || (call.method == "POST" && response.status <= 302);
		if(becomesGet && call.method != "HEAD") {
			call.method = "GET";
			call.data = "";
		}
		return call;
	}
}

httpExchange httpClient::send(const httpRequest& request) {
	const curlHandle handle(curl_easy_init());
	const double deadline = wallClock::preciseNow() + request.timeout;
	hopCall call = {request.start, request.method, request.data};
	if(call.url.empty()) call.url = firstUrl(request);
	httpExchange exchange;
	if(!handle) {
		exchange.failure = "libcurl cannot be started";
		exchange.failedUrl = call.url;
		return exchange;
	}
	bool redirecting = true;
	while(redirecting && exchange.hops.size() <= MAX_REDIRECTS) {
		hopResult hop = perform(handle.get(), request, call, deadline);
		if(!hop.failure.empty()) {
			exchange.failure = hop.failure;
			exchange.failedUrl = call.url;
			return exchange;
		}
		redirecting = request.follow && !hop.response.next.empty();
		if(redirecting) call = redirected(call, hop.response);
		exchange.hops.push_back(std::move(hop.response));
	}
	exchange.redirectsCut = redirecting;
	return exchange;
}

std::string httpClient::linkedUrl(const std::string& link, const std::string& pageUrl) {
	if(link.empty()) return pageUrl;
	const curlUrl url(curl_url());
	if(curl_url_set(url.get(), CURLUPART_URL, pageUrl.c_str(), CURLU_URLENCODE) != CURLUE_OK) return link;
	// Asked for as it is, a link that is no url gets the reason in its failure.
	if(curl_url_set(url.get(), CURLUPART_URL, link.c_str(), LINK_FLAGS) != CURLUE_OK) return link;
	if(curl_url_set(url.get(), CURLUPART_FRAGMENT, nullptr, 0) != CURLUE_OK) return link;
	return withLoginOf(pageUrl, partOf(url.get(), CURLUPART_URL));
}
