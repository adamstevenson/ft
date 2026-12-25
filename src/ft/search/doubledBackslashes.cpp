#include "doubledBackslashes.h"

#include "fail.h"
#include "ftReport.h"
#include "regex.h"
#include "regexTools.h"

#include <algorithm>

namespace {
	// Two backslashes, not part of a longer run, before a letter PCRE escapes or a metacharacter.
	const std::string PAIR = "~(?<!\\\\)\\\\\\\\([dDsSwWbB.()\\[\\]{}?*+|^$/])~";
	// The flags that take a PCRE from the caller: tally's and stats' pattern, the line filters, and the
	// name regex of find and ls.
	const Strings FLAGS = {"--pattern", "--where", "--where-not", "--regex"};

	// The character after the first doubled backslash in the patterns: d for \\d.
	std::string firstPair(const Strings& patterns) {
		for(const std::string& pattern : patterns) {
			const std::optional<regex::match> found = regex::first(PAIR, pattern);
			if(found) return (*found)[1];
		}
		return "";
	}
}

int doubledBackslashes::answered(const std::function<int(const flagValues&)>& answer, const flagValues& flags,
	const std::string& modifiers) {
	const std::optional<flagValues> read = retryFlags(flags, modifiers);
	if(!read) return answer(flags);
	return answeredOrRetried([&]() { return answer(flags); }, [&]() { return answer(*read); }, patternsOf(flags));
}

int doubledBackslashes::answeredOrRetried(const std::function<int()>& asGiven, const std::function<int()>& readAgain,
	const Strings& patterns) {
	ftReport::defer();
	const ftReport::answer before = ftReport::answerSoFar();
	int exit = asGiven();
	if(exit != FT_NO_MATCH) {
		ftReport::release();
		return exit;
	}
	const ftReport::answer missed = ftReport::answerSoFar();
	ftReport::withdrawTo(before);
	exit = readAgain();
	if(exit == FT_NO_MATCH) {
		ftReport::withdrawTo(missed);
		ftReport::amendVerdict(missedWords(patterns));
	} else {
		ftReport::amendVerdict(matchedWords(patterns));
	}
	ftReport::release();
	return exit;
}

std::optional<flagValues> doubledBackslashes::retryFlags(const flagValues& flags, const std::string& modifiers) {
	const std::optional<Strings> read = retryPatterns(patternsOf(flags), modifiers);
	if(!read) return std::nullopt;
	flagValues retried = flags;
	std::size_t next = 0;
	for(const auto& [flag, value] : flags.all()) {
		if(!text::isOneOf(flag, FLAGS)) continue;
		retried.set(flag, (*read)[next]);
		next++;
	}
	return retried;
}

std::optional<Strings> doubledBackslashes::retryPatterns(const Strings& patterns, const std::string& modifiers) {
	Strings retried;
	for(const std::string& pattern : patterns) {
		retried.push_back(regex::replace(PAIR, "\\\\$1", pattern));
		if(!regexTools::problem(retried.back(), modifiers).empty()) return std::nullopt;
	}
	if(retried == patterns) return std::nullopt;
	return retried;
}

Strings doubledBackslashes::compiling(const Strings& patterns, const std::string& modifiers) {
	const auto isBad = [&](const std::string& pattern) { return !regexTools::problem(pattern, modifiers).empty(); };
	if(std::none_of(patterns.begin(), patterns.end(), isBad)) return patterns;
	const std::optional<Strings> read = retryPatterns(patterns, modifiers);
	if(!read) return patterns;
	const std::string escaped = firstPair(patterns);
	ftReport::reading("read \\\\" + escaped + " as \\" + escaped + ": as given, with doubled backslashes, the pattern does"
		" not compile");
	return *read;
}

Strings doubledBackslashes::patternsOf(const flagValues& flags) {
	Strings patterns;
	for(const auto& [flag, value] : flags.all()) {
		if(text::isOneOf(flag, FLAGS)) patterns.push_back(value);
	}
	return patterns;
}

std::string doubledBackslashes::matchedWords(const Strings& patterns) {
	const std::string escaped = firstPair(patterns);
	return " (read \\\\" + escaped + " as \\" + escaped + ": the pattern had doubled backslashes)";
}

std::string doubledBackslashes::badPatternWords(const std::string& pattern) {
	const std::string escaped = firstPair({pattern});
	if(escaped.empty()) return "";
	return "; its backslashes are doubled: write \\" + escaped + " for \\\\" + escaped;
}

std::string doubledBackslashes::missedWords(const Strings& patterns) {
	const std::string escaped = firstPair(patterns);
	return "; read with \\" + escaped + " for \\\\" + escaped + " it matches nothing either";
}
