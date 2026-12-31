#include "gitConfig.h"

#include "gitOptions.h"
#include "regex.h"
#include "secretRules.h"

#include <algorithm>
#include <functional>

namespace {
	const Strings READS = {"--get", "--get-all", "--get-regexp", "--get-urlmatch", "--list", "-l"};
	// The subcommands that say the same, first among the words. A git too old for them refuses the word as a key.
	const Strings READING_WORDS = {"get", "list"};
	// Options that only narrow or shape what is read. -z is not among them: it parts a key from its value by a line break.
	const Strings SHAPES = {"--global", "--system", "--local", "--worktree", "--show-origin", "--show-scope",
		"--show-names", "--name-only", "--includes", "--no-includes", "--type", "--bool", "--int", "--bool-or-int", "--path",
		"--all", "--regexp", "--default", "--url", "--value", "--fixed-value"};
	// Those of them that take the next word as their value.
	const Strings VALUED = {"--type", "--default", "--url", "--value"};
	// A word that says a key holds a secret, and the rest of its name.
	const std::string SECRET_NAME = "(?:token|secret|pass|extraheader|cookie|credential|api-?key|private-?key|access-?key)";
	const std::string SECRET_KEY = "~" + SECRET_NAME + "~i";
	const std::string SECRET_PAIR = "~^(.*?" + SECRET_NAME + "[^\\s=]*[= ]).+$~i";
	// Up to the last @ before the path, as a password may hold one.
	const std::string WEB_USER = "~((?:https?|ftps?|smtps?|socks5?h?)://)[^/\\s]+@~i";
	// The value of a "key=value" or "key value" line.
	const std::string PAIR = "~^[^\\s=]+[= ](.+)$~";
	const std::string MASK = "[masked]";

	bool asksToRead(const Strings& options) {
		if(options.empty()) return false;
		if(text::isOneOf(options[0], READING_WORDS)) return true;
		Strings names;
		for(const std::string& option : gitOptions::withoutValues(options, VALUED)) {
			if(text::isOneOf(option, READS)) return true;
			if(!text::startsWith(option, "-")) names.push_back(option);
		}
		// One key and no value: git config user.email.
		return names.size() == 1 && text::contains(names[0], ".");
	}

	std::string maskedLine(const std::string& given, bool isSecret) {
		const std::string line = regex::replace(WEB_USER, "${1}" + MASK + "@", given);
		if(line.empty()) return line;
		if(const std::optional<regex::match> pair = regex::first(SECRET_PAIR, line)) return (*pair)[1] + MASK;
		if(isSecret) return MASK;
		std::string value = line;
		if(const std::optional<regex::match> pair = regex::first(PAIR, line)) value = (*pair)[1];
		if(secretRules::tokenKind(value).empty()) return line;
		return line.substr(0, line.size() - value.size()) + MASK;
	}
}

std::string gitConfig::refusal(const Strings& options) {
	for(const std::string& option : options) {
		const std::string name = option.substr(0, option.find('='));
		if(!text::startsWith(option, "-") || text::isOneOf(name, READS) || text::isOneOf(name, SHAPES)) continue;
		return "git config " + option + " is not a reading option; config runs here only to read ("
			+ text::join(", ", READS) + ", or one key)";
	}
	if(asksToRead(options)) return "";
	return "git config " + text::join(" ", options) + " would set a value; config runs here only to read ("
		+ text::join(", ", READS) + ", or one key)";
}

Strings gitConfig::longSecrets(const std::string& listing) {
	Strings secrets;
	for(const std::string& entry : text::split(std::string(1, '\0'), listing)) {
		const std::size_t keyEnd = std::min(entry.find('\n'), entry.size());
		if(entry.find('\n', keyEnd + 1) == text::npos || !regex::matches(SECRET_KEY, entry.substr(0, keyEnd))) continue;
		secrets.push_back(entry.substr(keyEnd + 1));
	}
	std::ranges::sort(secrets, std::ranges::greater(), &std::string::size);
	return secrets;
}

std::string gitConfig::masked(const Strings& options, std::string output, const Strings& longSecrets) {
	for(const std::string& secret : longSecrets) output = text::replace(secret, MASK, output);
	const bool isSecret = !regex::kept(SECRET_KEY, options).empty();
	Strings lines;
	for(const std::string& line : text::split("\n", output)) lines.push_back(maskedLine(line, isSecret));
	return text::join("\n", lines);
}
