#include "jwtReport.h"

#include "base64.h"
#include "exactNumbers.h"
#include "fail.h"
#include "ftReport.h"
#include "regex.h"
#include "wallClock.h"
#include "wording.h"

#include <cmath>
#include <cstdlib>

namespace {
	const std::string JWT = "~^[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]+\\.[A-Za-z0-9_-]*$~";
	// The seconds from now to a claim up to this one fit a long long.
	constexpr double LATEST_EPOCH = 9e18;

	// The JSON text of one part of a token, laid out; nothing when it is not an object or a list. One nested too deep
	// to be laid out is shown as it is.
	std::optional<std::string> partOf(const std::string& segment) {
		const std::string text = base64::decoded(segment).value_or("");
		const Json::Parsed parsed = Json::parse(text);
		const bool isPart = parsed.isValid() && (parsed.value.isObject() || parsed.value.isList());
		if(!isPart && parsed.problem != Json::TOO_DEEP) return std::nullopt;
		return exactNumbers::pretty(text);
	}

	// "exp 2026-12-08 17:42:05 UTC: expires in 2h00m".
	std::string timeLine(const std::string& claim, long long epoch) {
		const long long now = wallClock::now();
		const std::string when = claim + " " + wallClock::format("Y-m-d H:i:s", epoch, "UTC") + " UTC: ";
		const std::string distance = duration::age(std::llabs(epoch - now));
		const bool isAhead = epoch > now;
		if(claim == "exp" && isAhead) return when + "expires in " + distance;
		if(claim == "exp") return when + "expired " + distance + " ago";
		if(claim == "nbf" && isAhead) return when + "not valid for another " + distance;
		if(claim == "nbf") return when + "valid since " + distance + " ago";
		if(isAhead) return when + "issued " + distance + " in the future";
		return when + "issued " + distance + " ago";
	}

	// '' for a claim that is no number.
	std::string claimLine(const std::string& claim, const Json& value) {
		if(!value.isNumber() && !text::isNumeric(value.textView())) return "";
		if(std::abs(value.real()) > LATEST_EPOCH) return claim + " " + value.text() + ": too large to be a time\n";
		return timeLine(claim, value.integer()) + "\n";
	}
}

bool jwtReport::isIn(const std::string& text) {
	if(!regex::matches(JWT, text)) return false;
	return !Json::parse(partOf(text.substr(0, text.find('.'))).value_or("")).value["alg"].isNull();
}

int jwtReport::show(const std::string& token, const std::string& how) {
	Strings parts = text::split(".", token);
	parts.resize(3);
	const std::optional<std::string> headerText = partOf(parts[0]);
	if(!headerText) fail("this is not valid jwt: its header does not decode");
	const std::optional<std::string> claimsText = partOf(parts[1]);
	const Json header = Json::parse(*headerText).value;
	const Json claims = Json::parse(claimsText.value_or("")).value;
	std::string verdict = "decoded jwt (" + how + ")";
	if(!claimsText) verdict += ", less its claims, which are cut, damaged or encrypted";
	ftReport::verdict(verdict + "; the signature is NOT verified");
	ftReport::label("header: " + *headerText + "\n");
	if(claimsText) ftReport::row("claims: " + *claimsText + "\n", *claimsText + "\n");
	for(const char* name : {"exp", "nbf", "iat"}) {
		const std::string line = claimLine(name, claims[name]);
		if(!line.empty()) ftReport::label(line);
	}
	std::string algorithm = "no alg";
	if(!header["alg"].isNull()) algorithm = header["alg"].text();
	ftReport::label("signature: " + std::to_string(parts[2].size()) + " characters (" + algorithm
		+ "), not verified: ft decode checks no signatures\n");
	if(!claimsText) return FT_ERROR;
	return FT_OK;
}
