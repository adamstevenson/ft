#pragma once
#include "text.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The shapes of secrets. A token with a format of its own is a likely secret; a password=, secret= or
// token= assignment is a possible one, since only its name says it is secret, and so is the password of a URL.
class secretRules {
public:
	// The part of a pattern that leads to the password of a URL; its one group is the scheme. The user may be missing, as
	// in redis://:password@host. Digits up to a slash are a port and [ starts an IPv6 address: https://host:8080/@scope/name
	// has no password. The scheme is bounded and starts no search within a run of letters, as a line may be one.
	static inline const std::string BEFORE_URL_PASSWORD = "(?:(?<![A-Za-z])([A-Za-z][A-Za-z0-9+.-]{0,30}+))?+"
		"://[^/\\s:@\\[]*+:(?!\\d{1,5}/)";

	struct finding {
		std::string kind;
		// The value masked, for a URL its scheme and the length of the password, or for a whole file its size.
		std::string shown;
		bool isLikely = false;
	};

	struct lineFindings {
		std::vector<finding> secrets;
		// False when PCRE gave up on the line, which may then hold more.
		bool isWhole = true;
	};

	// A token of a known format: the place of its format among those known, and tokenKind()'s words for it.
	struct token {
		std::size_t rank;
		std::string kind;
	};

	// Findings about the file as a whole.
	static std::vector<finding> fileFindings(const std::string& name, std::string_view content);
	static lineFindings onLine(std::string_view line);
	// "Stripe secret key (sk_live_)": the kind of the first known token the value holds, with the prefix
	// that format publishes, which tells a key's kind and mode but none of its secret part; '' for none.
	static std::string tokenKind(std::string_view value);
	// The same token. No token spans lines, so that of a text is the lowest ranked, first one of its parts.
	static std::optional<token> firstToken(std::string_view value);
	// A stand-in such as changeme or your_api_key_here: a placeholder word in letters and punctuation
	// only, since a real key mixes in digits.
	static bool isPlaceholder(std::string_view value);
};
