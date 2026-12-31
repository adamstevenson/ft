#include "secretRules.h"

#include "encoding.h"
#include "orderedMap.h"
#include "regex.h"
#include "wording.h"

#include <algorithm>
#include <utility>

namespace {
	struct tokenShape {
		std::string kind;
		std::string pattern;
	};

	const std::string PRIVATE_KEY = "private key";

	const std::vector<tokenShape> TOKENS = {
		{PRIVATE_KEY, "~-----BEGIN (?:(?:RSA|DSA|EC|OPENSSH|ENCRYPTED|PGP) )?PRIVATE KEY(?: BLOCK)?-----~"},
		{"AWS access key", "~\\b(?:AKIA|ASIA)[0-9A-Z]{16}\\b~"},
		{"GitHub token", "~\\b(?:gh[pousr]_[A-Za-z0-9]{36,}|github_pat_[A-Za-z0-9_]{22,})~"},
		{"Slack token", "~\\bxox[abposr]-[A-Za-z0-9-]{10,}~"},
		{"Slack webhook", "~https://hooks\\.slack\\.com/services/[A-Za-z0-9/]{20,}~"},
		{"Stripe secret key", "~\\b[rs]k_(?:live|test)_[A-Za-z0-9]{16,}~"},
		{"Anthropic key", "~\\bsk-ant-[A-Za-z0-9_-]{20,}~"},
		// With a digit and a long run of letters and digits near its start, which the names of CSS classes lack.
		{"OpenAI key", "~\\bsk-(?!ant-)(?=[A-Za-z_-]{0,200}+[0-9])(?=[A-Za-z0-9_-]{0,200}?[A-Za-z0-9]{16})"
			"[A-Za-z0-9_-]{20,}~"},
		{"Google API key", "~\\bAIza[0-9A-Za-z_-]{35}~"},
		{"JWT", "~\\beyJ[A-Za-z0-9_-]{8,}\\.eyJ[A-Za-z0-9_-]{8,}\\.[A-Za-z0-9_-]{8,}~"},
	};
	// Pass counts only as the whole last word of a name: DB_PASS and dbPass, where bypass, compass and pass_rate are none.
	const std::string SECRET_WORD = "(passphrase|passw(?:or)?d|pwd|secret_?key|secret|private_?key|token|api_?key|"
		"access_?key|account_?key|auth_?key|credentials?"
		"|(?:(?<![A-Za-z0-9])pass|(?-i:Pass|(?<=[a-z0-9])PASS))(?![\\w.-]))";
	// The end of a name: one of these words and what a separator adds to it.
	const std::string NAME_END = "(" + SECRET_WORD + "(?:[_.-][A-Za-z0-9_.-]{0,60}+)?+)";
	const std::string QUOTED_VALUE = "([\"'])((?:[^\"'\\\\]++|\\\\.|(?!\\3)[\"'])++)\\3";
	// A type between the name and the =, as in API_KEY: &'static str = or token: Optional[str] =.
	const std::string TYPE = "(?:&(?:'\\w{1,20}+\\s++)?+)?+[A-Za-z_][\\w.:]{0,30}+(?:[<\\[][\\w&<>\\[\\]|?.,: ']{0,30}+)?+"
		"\\??+(?:\\s*+\\|\\s*+\\w{1,20}+){0,3}+\\s*+=(?![=>])";
	// The letters before a literal: b'..', rb"..". A formatted text with a {name} in it is put together, no secret.
	const std::string LITERAL_PREFIX = "(?:(?![fr]{1,2}+[\"'][^\"'{]{0,200}+\\{)[A-Za-z]{1,2}+(?=[\"']))?+";
	// Such a name, then = : or =>, then a value in quotes, or a bare one. Nothing is matched twice over, since a long line
	// of data may hold these words by chance.
	const std::string ASSIGNMENT = "~" + NAME_END + "[\"']?\\s*+(?|(?:=>|:=|=|:(?:\\s*+" + TYPE + ")?+)\\s*+"
		+ LITERAL_PREFIX + QUOTED_VALUE + "|(?:=>|:=|=|:)\\s*+()([^\\s\"'`,;]++))~i";
	// define('DB_PASSWORD', '...') of PHP.
	const std::string DEFINITION = "~\\bdefine\\s*+\\(\\s*+[\"'][\\w.-]{0,60}?" + NAME_END + "[\"']\\s*+,\\s*+"
		+ QUOTED_VALUE + "~i";
	const Strings ASSIGNMENTS = {ASSIGNMENT, DEFINITION};
	// The groups of both.
	constexpr std::size_t NAME = 1;
	constexpr std::size_t QUOTE = 3;
	constexpr std::size_t VALUE = 4;
	// What stands before the value of a setting that has a line for itself, as in .env, .ini and .properties files.
	const std::string SETTING_NAME = "~^\\s*+(?:export\\s++)?[\\w.-]++\\s*+(?:=>|:=|=|:)\\s*+$~";
	// Such a value, on a line without blanks behind it, and what ends it there.
	const std::string SETTING_VALUE = "~^([^\\s\"'`]++)\\S*+\\s*+$~";
	const std::string NEXT_SETTING = "~[,;]++[\\w.-]++[=:]~";
	// Endings that make the name one of something about the secret: password_file, token_url, access_key_id.
	const std::string ABOUT_SECRET = "~[_.-](?:id|name|type|file|path|dir|ur[li]|endpoint|prefix|header|field|label|hint|"
		"policy|count|limit|length|size|min|max|ttl|timeout|expir\\w*|in|at)$~i";
	const std::string ALL_SECRET_WORDS = "~" + SECRET_WORD + "~i";
	// A piece of every token, URL and assignment, so a line without one is passed over in a single search.
	const std::string ANY_SIGN = "~-----BEGIN|AKIA|ASIA|gh[pousr]_|github_pat_|xox|hooks\\.slack|"
		"[rs]k[_-]|AIza|eyJ|pass|pwd|secret|token|key"
		"|credential|://~i";
	// Values that point elsewhere: a variable, a call, a template, the path of a file, an attribute chain.
	const std::string ANY_REFERENCE = "^[${<\\[]|\\$\\{|\\{\\{|->|::|^[.\\~]{0,2}/[\\w./-]*\\.[A-Za-z]{2,5}$|"
		"^[A-Za-z_][A-Za-z0-9_]*(?:\\.[A-Za-z_][A-Za-z0-9_]*)+$";
	const std::string BARE_REFERENCE = "~^[%@&*]|\\(|" + ANY_REFERENCE + "~";
	// In quotes these signs belong to the value, but for the templates %env(NAME)%, %NAME%, %(name)s and @name@.
	const std::string QUOTED_REFERENCE = "~^%(?:env\\(.*\\)|\\w+)%$|^%\\(\\w+\\)s$|^@[\\w.-]+@$|" + ANY_REFERENCE + "~";
	// The first URL password that no quote, bracket or further URL cuts off; digits before other signs are a port too.
	const std::string URL_PASSWORD = "~" + secretRules::BEFORE_URL_PASSWORD + "(?!\\d{1,5}[,;?#)\\]}\\\\])"
		"([^\\s@\"'`<>:]{0,1000}+(?::(?!//)[^\\s@\"'`<>:]{0,1000}+){0,4}+)@~";
	// The groups of URL_PASSWORD.
	constexpr std::size_t SCHEME = 1;
	constexpr std::size_t PASSWORD = 2;
	// A variable or a template in the place of a URL's password, where %40 is a character: $pass, {password}, %s, %PASS%.
	const std::string URL_REFERENCE = "~[{}]|^(?:\\[|\\$[A-Za-z_(]|%(?![0-9A-Fa-f]{2})|%\\w+%$|\\\\\\()~";
	// What documentation writes there: user:password@host.
	const std::string URL_STAND_IN = "~^(?:(?:my|your|the|db|user)?[_-]?(?:passw(?:or)?d|passphrase|pass|pwd|pw|secret|token)"
		"|p|\\*+|x+|\\.{3})$~i";
	// Each word stands apart from other letters, as a real password may hold those of one: mastodon. The keys that AWS
	// publishes in its documentation run on into EXAMPLEKEY.
	const std::string PLACEHOLDER = "~(?<![A-Za-z])(?:"
		"(?:changeme|example|placeholder|dummy|sample|redacted|todo|x{4,})(?![A-Za-z])|your[_-])"
		"|\\*{4}|(?-i:EXAMPLEKEY$)~i";
	const std::string PLACEHOLDER_SHAPE = "~^[A-Za-z_.*<>\\[\\] -]{1,40}$~";
	// The published head of a key format: sk_live_, rk_test_, ghp_, github_pat_, xoxb-, sk-ant-, sk-proj-, eyJ.
	const std::string TOKEN_PREFIX = "~^(?:[a-z]{2,6}[_-](?:(?:live|test|ant|proj|svcacct|pat)[_-])?|eyJ|AKIA|ASIA|AIza)~";
	// The key of AWS's documentation. On a line of its own it is still told under a name other than that documentation's
	// aws_access_key_id, as it was filled in there: AWS_KEY=.
	const std::string AWS_EXAMPLE = "~^(?:AKIA|ASIA)[0-9A-Z]*EXAMPLE$~";
	const std::string OWN_SETTING = "~^\\s{0,99}+(?:export\\s++)?(?![\\w.-]{0,99}access_?key)[\\w.-]{1,99}+\\s*+[=:]\\s*+$~i";
	// Other keys of documentation hold nothing but x behind their prefix.
	const std::string BLANKED_TOKEN = "~^(?:AKIA|ASIA|AIza|eyJ(?=x+\\.eyJx)"
		"|https://hooks\\.slack\\.com/services/(?:T[0X]+/B[0X]+/)?"
		"|[a-z]{2,6}[_-](?:(?:live|test|ant|proj|svcacct|pat)[_-])?(?:api\\d\\d-)?)(?:[Xx/_-]|\\.(?:eyJ)?)+$~";
	// A real value mixes characters: a digit, both cases, or a symbol.
	const std::string MIXED = "~[0-9]|[A-Z].*[a-z]|[a-z].*[A-Z]|[^A-Za-z0-9_]~";
	// A sentence mixes them too, so of words with spaces one mixes letters with digits, or there is a symbol no sentence
	// has.
	const std::string MIXED_WORDS = "~[A-Za-z][0-9]|[0-9][A-Za-z]|[#$@^+=\\~]~";
	constexpr std::size_t SHORTEST_VALUE = 8;
	constexpr std::size_t SHOWN_PREFIX = 4;
	const std::string ENV_FILE = "~^\\.env(?:\\..+)?$~";
	const std::string ENV_TEMPLATE = "~\\.(?:example|sample|template|dist|defaults)$~";
	// On one line, as the next setting is no value of an empty one.
	const std::string ENV_VALUE = "~^[ \\t]*(?:export[ \\t]+)?[A-Za-z_][A-Za-z0-9_]*[ \\t]*=[ \\t]*\\S~m";
	const Strings CREDENTIAL_FILES = {"credentials.json", ".netrc", ".pgpass", ".git-credentials"};

	std::string characters(const std::string& value) {
		return std::to_string(encoding::length(value));
	}

	// The first characters and the length: enough to recognise a value, never enough to use it.
	std::string masked(const std::string& value) {
		return value.substr(0, utf8Text::charStart(value, SHOWN_PREFIX)) + "… (" + characters(value) + " chars)";
	}

	// Before is what the line holds in front of the token.
	bool isExample(const std::string& token, std::string_view before) {
		if(regex::matches(AWS_EXAMPLE, token)) return !regex::matches(OWN_SETTING, before);
		return regex::matches(BLANKED_TOKEN, token);
	}

	bool isReference(const std::string& value, bool isQuoted) {
		if(isQuoted) return regex::matches(QUOTED_REFERENCE, value);
		return regex::matches(BARE_REFERENCE, value);
	}

	bool looksReal(const std::string& value, bool isQuoted) {
		if(value.size() < SHORTEST_VALUE || isReference(value, isQuoted)) return false;
		if(regex::matches(PLACEHOLDER, value)) return false;
		if(text::contains(value, " ")) return regex::matches(MIXED_WORDS, value);
		return regex::matches(MIXED, value);
	}

	// A password in a URL is one however short it is, and of letters alone.
	bool isRealUrlPassword(const std::string& password) {
		return !password.empty() && !regex::matches(URL_REFERENCE, password) && !regex::matches(URL_STAND_IN, password)
			&& !regex::matches(PLACEHOLDER, password);
	}

	// The last secret word of a name, which says what it is a name of: AWS_SECRET_ACCESS_KEY is that of an access key.
	regex::match secretWordOf(const std::string& name) {
		return regex::all(ALL_SECRET_WORDS, name).back();
	}

	// token_count: 12345678 counts tokens, where password: 12345678 is one.
	bool isAboutSecret(const std::string& name, const std::string& value) {
		const std::string ending = name.substr(secretWordOf(name).end());
		return !ending.empty() && (text::isDigits(value) || regex::matches(ABOUT_SECRET, ending));
	}

	// A part of a line.
	struct span {
		std::size_t start;
		std::size_t end;
	};

	span spanOf(const regex::group& group) {
		const auto start = static_cast<std::size_t>(group.offset);
		return {start, start + group.text.size()};
	}

	// In order, and those that overlap as one.
	std::vector<span> joined(std::vector<span> spans) {
		std::ranges::sort(spans, {}, &span::start);
		std::vector<span> apart;
		for(const span& each : spans) {
			if(apart.empty() || each.start >= apart.back().end) {
				apart.push_back(each);
			} else {
				apart.back().end = std::max(apart.back().end, each.end);
			}
		}
		return apart;
	}

	// An assignment whose value is a token already found is that token, not a second secret. The tokens are joined().
	bool isFoundToken(const span& value, const std::vector<span>& tokens) {
		const auto next = std::ranges::upper_bound(tokens, value.start, {}, &span::end);
		return next != tokens.end() && next->start < value.end;
	}

	// A bare value ends at a comma or semicolon, as in code; the only one of its line holds them.
	std::string valueOf(const regex::match& assignment, std::string_view line) {
		const std::string& value = assignment[VALUE];
		const auto start = static_cast<std::size_t>(assignment.groups[VALUE].offset);
		if(!assignment[QUOTE].empty() || !regex::matches(SETTING_NAME, line.substr(0, start))) return value;
		const std::optional<regex::match> whole = regex::first(SETTING_VALUE, line.substr(start));
		if(!whole) return value;
		const std::string& written = (*whole)[1];
		const std::optional<regex::match> next = regex::first(NEXT_SETTING, written);
		if(next) return written.substr(0, static_cast<std::size_t>(next->offset()));
		return text::trimRight(written, ",;");
	}

	std::string assignmentKind(const std::string& name) {
		static const orderedMap<std::string, std::string> KIND_WORDS = {{"passwd", "password"},
			{"pwd", "password"}, {"pass", "password"}, {"passphrase", "password"}, {"apikey", "api key"},
			{"accesskey", "access key"}, {"accountkey", "account key"}, {"authkey", "auth key"}, {"secretkey", "secret key"},
			{"privatekey", "private key"}, {"credential", "credentials"}};
		const std::string kind = text::replace("_", "", text::lower(secretWordOf(name)[0]));
		return KIND_WORDS.get(kind, kind) + " assignment";
	}
}

std::vector<secretRules::finding> secretRules::fileFindings(const std::string& name, std::string_view content) {
	if(text::isOneOf(name, CREDENTIAL_FILES)) {
		if(content.find_first_not_of(" \t\r\n") == std::string_view::npos) return {};
		return {{"credentials file", byteSize::label(static_cast<long long>(content.size())), true}};
	}
	if(!regex::matches(ENV_FILE, name) || regex::matches(ENV_TEMPLATE, name)) return {};
	const long long values = regex::count(ENV_VALUE, content);
	if(values == 0) return {};
	return {{".env file", quantity::of(values, "value", "values"), true}};
}

secretRules::lineFindings secretRules::onLine(std::string_view line) {
	if(!regex::matches(ANY_SIGN, line)) return {{}, !regex::lastFailed()};
	lineFindings found;
	std::vector<span> tokens;
	for(const tokenShape& token : TOKENS) {
		const std::vector<regex::match> matches = regex::all(token.pattern, line);
		found.isWhole = found.isWhole && !regex::lastFailed();
		for(const regex::match& match : matches) {
			const span place = spanOf(match.groups[0]);
			tokens.push_back(place);
			if(isExample(match[0], line.substr(0, place.start))) continue;
			std::string shown = "key block";
			if(token.kind != PRIVATE_KEY) shown = masked(match[0]);
			found.secrets.push_back({token.kind, shown, true});
		}
	}
	tokens = joined(std::move(tokens));
	std::vector<span> passwords;
	const std::vector<regex::match> urls = regex::all(URL_PASSWORD, line);
	found.isWhole = found.isWhole && !regex::lastFailed();
	for(const regex::match& url : urls) {
		const span place = spanOf(url.groups[PASSWORD]);
		if(isFoundToken(place, tokens) || !isRealUrlPassword(url[PASSWORD])) continue;
		found.secrets.push_back({"password in a URL", url[SCHEME] + "://… (" + characters(url[PASSWORD]) + " chars)", false});
		passwords.push_back(place);
	}
	tokens.insert(tokens.end(), passwords.begin(), passwords.end());
	tokens = joined(std::move(tokens));
	for(const std::string& pattern : ASSIGNMENTS) {
		const std::vector<regex::match> assignments = regex::all(pattern, line);
		found.isWhole = found.isWhole && !regex::lastFailed();
		for(const regex::match& assignment : assignments) {
			const std::string value = valueOf(assignment, line);
			const bool isFound = isFoundToken(spanOf({value, assignment.groups[VALUE].offset}), tokens);
			const bool isQuoted = !assignment[QUOTE].empty();
			if(!isFound && looksReal(value, isQuoted) && !isAboutSecret(assignment[NAME], value)) {
				found.secrets.push_back({assignmentKind(assignment[NAME]), masked(value), false});
			}
		}
	}
	return found;
}

std::string secretRules::tokenKind(std::string_view value) {
	const std::optional<token> found = firstToken(value);
	if(!found) return "";
	return found->kind;
}

std::optional<secretRules::token> secretRules::firstToken(std::string_view value) {
	const std::size_t shapeCount = TOKENS.size();
	for(std::size_t rank = 0; rank < shapeCount; rank++) {
		const auto match = regex::first(TOKENS[rank].pattern, value);
		if(!match) continue;
		const auto prefix = regex::first(TOKEN_PREFIX, (*match)[0]);
		if(!prefix) return token{rank, TOKENS[rank].kind};
		return token{rank, TOKENS[rank].kind + " (" + (*prefix)[0] + ")"};
	}
	return std::nullopt;
}

bool secretRules::isPlaceholder(std::string_view value) {
	return regex::matches(PLACEHOLDER_SHAPE, value) && regex::matches(PLACEHOLDER, value);
}
