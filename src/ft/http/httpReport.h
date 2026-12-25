#pragma once
#include "decodedBody.h"
#include "httpBodyView.h"
#include "httpClient.h"

#include <string>

// Turns an exchange into the reply: the one-sentence summary first, then the detail behind it.
class httpReport {
public:
	// The exchange is one that got a response.
	httpReport(httpRequest request, httpExchange exchange, const httpDisplay& display);

	static std::string failureSentence(const httpRequest& request, const httpExchange& exchange);

	// The summary is the verdict; the body as shown is the data a next step reads.
	void write() const;
	// One answer among several: its summary heads its block, as the verdict heads a single answer.
	void writeSection() const;
	// One answer among several on one line, no body: "GET url → 301→302→200 OK in 84 ms, body 5120 bytes
	// (measured), text/html", each redirect's status before the final one, then the X-* headers, which carry what
	// tells two deployments apart (a version, a build, a request id), unless every header follows the row. The time
	// is there because, measured, every run of a timing question re-fetched each url alone.
	std::string line() const;
	// The headers shown, a line each, indented: under headers: in an answer, or under its row among several.
	std::string headerRows() const;

	// 'client error', 'server error', or '' for any other status.
	std::string statusKind() const;
	std::string statusText() const;
	int status() const { return final().status; }
	// Whether a header line named a cookie without its value.
	bool hidesCookies() const;
	// Whether a certificate was not checked on the way, and the note that says so, given once for all answers.
	bool wasUnverified() const;
	static void noteUnverified(const std::string& host);
	// Why the answer broke off, '' for a whole one.
	const std::string& cut() const { return final().cut; }
	const std::string& finalBody() const { return final().body; }
	decodedBody readableBody() const;
	const std::string& finalUrl() const { return final().url; }
	const std::string& method() const { return request.method; }
	const std::string& url() const { return request.url; }
	const std::string& host() const { return request.host; }
	// The url asked for, and the Host header sent with it.
	std::string requested() const { return requested(request); }
	bool wasRedirected() const { return exchange.hops.size() > 1; }
	long long totalMilliseconds() const;
	std::string mediaType() const;
	// '' for a header the answer does not have.
	std::string header(const std::string& name) const;
	// Every value of a header that lists its values, ", " between them, as one line would give them.
	std::string joinedHeader(const std::string& name) const;

private:
	httpRequest request;
	httpExchange exchange;
	httpDisplay display;

	const httpResponse& final() const { return exchange.hops.back(); }
	static std::string requested(const httpRequest& request);
	static std::string redirects(std::size_t count);
	std::string summary() const;
	std::string outcome() const;
	std::string sizeAndType() const;
	std::string measuredSizeAndType() const;
	std::string contentType() const;
	std::string redirectNote() const;
	// "; the answer broke off: ...", '' for a whole one.
	std::string cutClause() const;
	void writeDetails() const;
	void writeBody() const;
	std::string redirectChain() const;
	std::string headerBlock() const;
	std::string headerLine(const std::string& name, const std::string& value) const;
	std::string cookieShown(const std::string& value) const;
	std::string timingLine() const;
	std::string addressLine() const;
};
