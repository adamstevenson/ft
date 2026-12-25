#pragma once
#include "argParser.h"
#include "text.h"

#include <functional>
#include <optional>
#include <string>

// A pattern whose backslashes arrived doubled: a caller that escapes its JSON twice sends \\d, which
// PCRE reads as a literal backslash and a d. Measured: five ft_tally calls in a row matched nothing for
// that alone. A search that matched nothing with such a pattern runs once more with each doubled
// backslash before a regex escape or metacharacter read as one; a search that matched anything is
// never run again.
class doubledBackslashes {
public:
	// The answer's exit for the flags; when it found nothing and a pattern flag's backslashes arrived doubled, the
	// answer with them read as one if that finds anything, its verdict saying how the pattern was read. Both
	// answers are kept back until one stands. The answer takes the flags and answers through ftReport.
	static int answered(const std::function<int(const flagValues&)>& answer, const flagValues& flags,
		const std::string& modifiers);
	// The same for any two runs of a search: as given, then with the patterns read again. patterns are those given.
	static int answeredOrRetried(const std::function<int()>& asGiven, const std::function<int()>& readAgain,
		const Strings& patterns);

	// The flags with each pattern flag's doubled backslashes read as one; nothing when no pattern holds a
	// doubled backslash, or when one read so no longer compiles.
	static std::optional<flagValues> retryFlags(const flagValues& flags, const std::string& modifiers);
	// The same for a list of patterns.
	static std::optional<Strings> retryPatterns(const Strings& patterns, const std::string& modifiers);
	// The patterns, read with single backslashes, and a note that says so, when one of them does not compile as given and
	// all do so; else as given.
	static Strings compiling(const Strings& patterns, const std::string& modifiers);
	// "; its backslashes are doubled: write \d for \\d" for a pattern that holds such, else ''.
	static std::string badPatternWords(const std::string& pattern);
	// The pattern flags given: --pattern, --where, --where-not and --regex.
	static Strings patternsOf(const flagValues& flags);

	// " (read \\d as \d: the pattern had doubled backslashes)", for a verdict the retry earned.
	static std::string matchedWords(const Strings& patterns);
	// "; read with \d for \\d it matches nothing either", for the original verdict when the retry missed too.
	static std::string missedWords(const Strings& patterns);
};
