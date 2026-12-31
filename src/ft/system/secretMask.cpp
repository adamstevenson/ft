#include "secretMask.h"

#include "encoding.h"
#include "regex.h"
#include "secretRules.h"
#include "wording.h"

namespace {
	// The password may hold a slash.
	const std::string URL_PASSWORD = "~" + secretRules::BEFORE_URL_PASSWORD + "[^\\s@]++@~";
	// A setting among others in one value, as a connection string, a query, a header or JSON holds it. Without quotes a
	// colon needs a blank behind it.
	const std::string SECRET_WORD = "[\\w.-]*(?:password|passwd|passphrase|pwd|secret|token"
		"|(?:secret|private|access|account|auth|api)[_-]?key|authorization|credentials)";
	const std::string SECRET_SETTING = "~(?:^|[\\s;?&,\"'])" + SECRET_WORD + "\\s*=\\s*[^\\s;&]"
		+ "|(?:^|[\\s;?&,\"'{])" + SECRET_WORD + ":[ \\t]+\\S"
		+ "|\"" + SECRET_WORD + "\"\\s*:\\s*\"[^\"]~i";
	// The value of an Authorization header alone. Basic is a word as well, so what follows it is no plain word.
	const std::string AUTHORIZATION = "~^[\"']?(?:Bearer|Basic(?=\\s+\\S+[A-Z0-9=+/]))\\s+[A-Za-z0-9+/_.=\\~-]{6,}+[\"']?$~";
	// A long run of letters and digits with no spaces or list separators, as random keys are.
	const std::string LONG_TOKEN = "~^(?=.*\\d)(?=.*[A-Za-z])[A-Za-z0-9+_=.-][A-Za-z0-9+/_=.-]{23,}$~";
	// A whole value that only points at the secret: ${VAULT:db/pass}, $DB_PASS, {{ db_pass }}, vault://path. Without
	// braces a name is in capitals, as $uperSecret1 is a password.
	const std::string REFERENCE = "~^(?:\\$\\{[^{}]+\\}|\\$[A-Z_][A-Z0-9_]*|\\{\\{[^{}]+\\}\\}"
		"|(?:vault|op|ssm|secretsmanager|keyvault|sops)://[^:@\\s]+)$~";
	constexpr std::size_t VALUE_CLIP = 300;
	constexpr std::size_t REFERENCE_CLIP = 80;

	// "looks like a Stripe secret key (sk_live_)", "a URL with a password (postgres://)", "holds a password or key",
	// "random-looking", or '' for a value with no telling shape.
	std::string kindOf(const std::string& value) {
		const std::string token = secretRules::tokenKind(value);
		if(!token.empty()) return "looks like a " + token;
		const std::optional<regex::match> url = regex::first(URL_PASSWORD, value);
		if(url) return "a URL with a password (" + (*url)[1] + "://)";
		if(regex::matches(SECRET_SETTING, value) || regex::matches(AUTHORIZATION, value)) return "holds a password or key";
		if(regex::matches(LONG_TOKEN, value)) return "random-looking";
		return "";
	}
}

bool secretMask::hides(const std::string& name, const std::string& value) {
	if(value.empty()) return false;
	return regex::matches(SECRET_NAME, name) || !kindOf(value).empty();
}

std::string secretMask::shown(const std::string& name, const std::string& value) {
	if(hides(name, value)) return masked(value);
	return utf8Text::clipped(value, VALUE_CLIP);
}

std::string secretMask::masked(const std::string& value) {
	const std::string kind = kindOf(value);
	if(kind.empty() && regex::matches(REFERENCE, value)) {
		return "[reference: " + utf8Text::clipped(value, REFERENCE_CLIP) + "]";
	}
	if(kind.empty() && secretRules::isPlaceholder(value)) return "[placeholder: " + value + "]";
	const std::string length = "[masked, " + std::to_string(encoding::length(value)) + " chars";
	if(kind.empty()) return length + "]";
	return length + ", " + kind + "]";
}
