#include "httpReport.h"

#include "certificateCheck.h"
#include "credentialHeaders.h"
#include "ftReport.h"
#include "localServer.h"
#include "networkTarget.h"
#include "regex.h"
#include "secretMask.h"
#include "urlParts.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>

namespace {
	// The summary line already gives the size and media type, so content-length and content-type are left to
	// show_headers with server and date.
	const Strings KEY_HEADERS = {"location", "cache-control"};
	// A request faster than this has no step worth a timing breakdown.
	constexpr long long TIMING_SHOWN_MS = 200;
}

httpReport::httpReport(httpRequest request, httpExchange exchange, const httpDisplay& display)
	: request(std::move(request)), exchange(std::move(exchange)), display(display) {}

std::string httpReport::failureSentence(const httpRequest& request, const httpExchange& exchange) {
	std::string where;
	if(!exchange.hops.empty()) where = " from " + exchange.failedUrl + " after " + redirects(exchange.hops.size());
	return request.method + " " + requested(request) + " → no response" + where
		+ ": " + exchange.failure + localServer::words(request.url);
}

void httpReport::write() const {
	ftReport::verdict(summary());
	writeDetails();
}

void httpReport::writeSection() const {
	ftReport::label("\n" + summary() + "\n");
	writeDetails();
}

std::string httpReport::line() const {
	std::string text = method() + " " + requested() + " → ";
	for(const httpResponse& hop : exchange.hops) {
		if(&hop != &final()) text += std::to_string(hop.status) + "→";
	}
	text += outcome();
	if(exchange.redirectsCut) text += " (stopped: the server kept redirecting)";
	text += " in " + std::to_string(totalMilliseconds()) + " ms, " + measuredSizeAndType() + cutClause();
	Strings custom;
	for(const auto& [name, value] : final().headers) {
		if(text::startsWith(name, "x-")) custom.push_back(headerLine(name, value));
	}
	if(!custom.empty() && !display.allHeaders) text += " | " + text::join("; ", custom);
	return text + localServer::words(request.url);
}

std::string httpReport::headerRows() const {
	std::string lines;
	for(const auto& [name, value] : final().headers) {
		const std::string line = headerLine(name, value);
		if(!line.empty()) lines += "  " + line + "\n";
	}
	return lines;
}

std::string httpReport::statusKind() const {
	if(status() >= 500) return "server error";
	if(status() >= 400) return "client error";
	return "";
}

std::string httpReport::statusText() const {
	return text::trim(std::to_string(status()) + " " + final().reason);
}

bool httpReport::hidesCookies() const {
	return !display.allHeaders && !header("set-cookie").empty();
}

long long httpReport::totalMilliseconds() const {
	long long total = 0;
	for(const httpResponse& hop : exchange.hops) total += hop.timing.total;
	return total;
}

std::string httpReport::mediaType() const {
	return text::lower(text::trim(text::split(";", header("content-type"))[0]));
}

std::string httpReport::header(const std::string& name) const {
	for(const auto& [headerName, value] : final().headers) {
		if(headerName == name) return value;
	}
	return "";
}

std::string httpReport::joinedHeader(const std::string& name) const {
	Strings values;
	for(const auto& [headerName, value] : final().headers) {
		if(headerName == name) values.push_back(value);
	}
	return text::join(", ", values);
}

std::string httpReport::requested(const httpRequest& request) {
	if(request.host.empty()) return request.url;
	return request.url + " (Host: " + request.host + ")";
}

std::string httpReport::redirects(std::size_t count) {
	return quantity::of(count, "redirect", "redirects");
}

std::string httpReport::summary() const {
	return method() + " " + requested() + " → " + outcome() + " in " + std::to_string(totalMilliseconds())
		+ " ms, " + sizeAndType()
		+ redirectNote() + cutClause();
}

// "404 Not Found (client error)".
std::string httpReport::outcome() const {
	const std::string kind = statusKind();
	if(kind.empty()) return statusText();
	return statusText() + " (" + kind + ")";
}

// A HEAD response has no body, so its size is the one the server announces, if any.
std::string httpReport::sizeAndType() const {
	const std::string type = contentType();
	if(method() != "HEAD") return byteSize::exact(static_cast<long long>(finalBody().size())) + " " + type;
	const std::string announced = header("content-length");
	if(announced.empty()) return "size not announced, " + type;
	return byteSize::exact(text::toInteger(announced)) + " " + type;
}

// "body 1834 bytes (measured), application/json": a row's count is the body as it came, so a question about body
// sizes needs no body shown. A HEAD answer has none, so it gives the size announced.
std::string httpReport::measuredSizeAndType() const {
	const std::string type = contentType();
	if(method() != "HEAD") {
		return "body " + quantity::of(finalBody().size(), "byte", "bytes") + " (measured), " + type;
	}
	const std::string announced = header("content-length");
	if(announced.empty()) return "no body (HEAD), size not announced, " + type;
	return "no body (HEAD), " + quantity::of(text::toInteger(announced), "byte", "bytes") + " announced, " + type;
}

std::string httpReport::contentType() const {
	const std::string type = mediaType();
	if(type.empty()) return "with no content type";
	return type;
}

std::string httpReport::cutClause() const {
	if(cut().empty()) return "";
	return "; the answer broke off: " + cut();
}

std::string httpReport::redirectNote() const {
	const std::size_t count = exchange.hops.size() - 1;
	if(exchange.redirectsCut) return " (stopped after " + redirects(count) + ": the server kept redirecting)";
	if(count > 0) return " (after " + redirects(count) + ")";
	return "";
}

void httpReport::writeDetails() const {
	if(text::isOneOf(method(), httpClient::WRITE_METHODS)) {
		ftReport::note(method() + " is a write request; the server may have changed state\n");
	}
	if(wasUnverified()) noteUnverified(request.host);
	if(!final().unreadEncoding.empty()) {
		ftReport::note("the body is as it came: its header names the encoding '" + final().unreadEncoding
			+ "', and ft http reads gzip, deflate, br and zstd\n");
	}
	ftReport::label(redirectChain() + headerBlock() + timingLine() + addressLine());
	if(display.maxBody > 0 && method() != "HEAD") writeBody();
}

void httpReport::writeBody() const {
	const decodedBody body = readableBody();
	httpBodyView::write(body.text, mediaType(), display);
	if(!body.charset.empty()) ftReport::note("the body was decoded from " + body.charset);
	if(body.strays > 0) {
		ftReport::note("the body is not UTF-8 as it says; " + quantity::of(body.strays, "stray byte", "stray bytes")
			+ " shown as U+FFFD");
	}
}

bool httpReport::wasUnverified() const {
	return std::any_of(exchange.hops.begin(), exchange.hops.end(),
		[](const httpResponse& hop) { return hop.unverified; });
}

void httpReport::noteUnverified(const std::string& host) {
	ftReport::note("the TLS certificate of " + host + " was not checked, because host pins its address\n");
}

// Text that broke off in the middle of a character is still text.
decodedBody httpReport::readableBody() const {
	return decodedBody::of(finalBody(), header("content-type"), !cut().empty());
}

std::string httpReport::redirectChain() const {
	if(!wasRedirected()) return "";
	std::string text = "redirects:\n";
	for(const httpResponse& hop : exchange.hops) {
		if(!hop.next.empty()) text += "  " + std::to_string(hop.status) + " " + hop.url + " → " + hop.next + "\n";
	}
	return text;
}

std::string httpReport::headerBlock() const {
	const std::string lines = headerRows();
	if(lines.empty()) return "";
	return "headers:\n" + lines;
}

// '' for a header left out. A cookie's value only when every header was asked for, as curl -i shows it; a
// credential never.
std::string httpReport::headerLine(const std::string& name, const std::string& value) const {
	if(name == "set-cookie") return "set-cookie: " + cookieShown(value);
	const bool isCustom = text::startsWith(name, "x-");
	if(!display.allHeaders && !isCustom && !text::isOneOf(name, KEY_HEADERS)) return "";
	const bool namesSecret = isCustom && !display.allHeaders && regex::matches(secretMask::SECRET_NAME, name);
	if(namesSecret || credentialHeaders::isCredential(name)) return name + ": … (hidden)";
	return name + ": " + value;
}

std::string httpReport::cookieShown(const std::string& value) const {
	if(display.allHeaders) return value;
	return text::trim(text::split("=", value, 2)[0]) + " (value hidden)";
}

std::string httpReport::timingLine() const {
	const long long total = totalMilliseconds();
	if(total < TIMING_SHOWN_MS && !display.allHeaders) return "";
	const httpTiming& timing = final().timing;
	std::string tls = "none";
	if(timing.tls > 0) tls = std::to_string(timing.tls);
	std::string line = "timing ms, cumulative like curl -w: dns " + std::to_string(timing.dns) + ", connect "
		+ std::to_string(timing.connect) + ", tls " + tls + ", first byte " + std::to_string(timing.firstByte)
		+ ", total " + std::to_string(timing.total);
	if(wasRedirected()) line += "; all " + std::to_string(exchange.hops.size()) + " requests " + std::to_string(total);
	return line + "\n";
}

// "address 104.20.23.154 port 443; certificate expires in 75 days": where a host name led, and how long an https
// server's certificate lasts; '' when the url gave the address and no certificate came.
std::string httpReport::addressLine() const {
	Strings parts;
	const std::string host = text::trim(urlParts::of(finalUrl()).value_or(urlParts()).host, "[]");
	if(!networkTarget::isAddress(host) && !final().address.empty()) {
		parts.push_back("address " + final().address + " port " + std::to_string(final().port));
	}
	const long long expires = final().certificateExpires;
	if(expires > 0) parts.push_back("certificate " + certificateCheck::untilExpiry(expires, wallClock::now()));
	if(parts.empty()) return "";
	return text::join("; ", parts) + "\n";
}
