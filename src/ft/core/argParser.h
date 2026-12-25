#pragma once
#include "json.h"
#include "orderedMap.h"
#include "text.h"

#include <string>

// The flags of one call by their canonical spelling. A boolean flag that was given has the value ''.
class flagValues {
public:
	bool has(const std::string& flag) const { return values.has(flag); }
	// The flag's value, or the fallback when it was not given.
	std::string text(const std::string& flag, const std::string& fallback = "") const {
		return values.get(flag, fallback); }
	// Refused when the value is no whole number.
	long long integer(const std::string& flag, long long fallback = 0) const;
	void set(const std::string& flag, const std::string& value = "") { values[flag] = value; }
	// Those of these flags that were given.
	flagValues only(const Strings& flags) const;
	const orderedMap<std::string, std::string>& all() const { return values; }

private:
	orderedMap<std::string, std::string> values;
};

struct parsedArguments {
	flagValues flags;
	Strings positional;
};

class argParser {
public:
	// Accepted and ignored by every command: the diff is off by default, and callers taught an older ft
	// still pass it.
	static constexpr const char* IGNORED_FLAG = "--no-diff";

	// ALL flags come first: ft <command> [flags...] <content/paths...>. Option parsing stops at the first
	// token that is not a flag of the command, and everything from there on is data, never looked at again.
	// That lets content that starts with a dash (markdown bullets, css custom properties, negative numbers)
	// pass through untouched. `--` ends option parsing for content spelled exactly like a real flag.
	//
	// The command's spec() is the one source for its options. An alias is folded onto its canonical flag. A
	// param with 'when' belongs to another command's CLI (regex options on ft replace) and is not read here.
	static parsedArguments parseSpec(const Json& spec, const Strings& arguments);

	// Every spelling a spec's flags answer to, aliases and IGNORED_FLAG included.
	static Strings flagSpellings(const Json& spec);
	// The flags a command's help lists: every one not marked hidden.
	static Strings visibleFlags(const Json& spec);
	// The options block of a command's help, rendered from its spec.
	static std::string optionsHelp(const Json& spec);
};
