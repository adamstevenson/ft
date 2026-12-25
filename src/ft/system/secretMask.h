#pragma once
#include <string>

// Environment values kept out of the transcript. A name that says it holds a secret is masked whatever its
// value, and so is a value shaped like a token whatever its name: a format ft secrets knows (a JWT, a
// provider's key), a password inside a URL or in a setting of its own ("Server=db;Password=..."), or a long
// random-looking run.
class secretMask {
public:
	// The pattern of a name that says it holds a secret. PWD and OLDPWD alone are the shell's folders.
	static inline const std::string SECRET_NAME = "~KEY|TOKEN|SECRET|PASS|AUTH|COOKIE|CREDENTIAL|PRIVATE"
		"|^(?!(?:OLD)?PWD$).*PWD~i";

	static bool hides(const std::string& name, const std::string& value);
	// The value as it may be shown: masked to its length and kind, or else clipped.
	static std::string shown(const std::string& name, const std::string& value);
	// What a masked value is, without what it says: "[masked, 32 chars, looks like a Stripe secret key
	// (sk_live_)]"; a value that is no secret is named for what it is instead: "[placeholder: changeme]",
	// "[reference: ${VAULT:db/pass}]".
	static std::string masked(const std::string& value);
};
