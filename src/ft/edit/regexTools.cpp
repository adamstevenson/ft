#include "regexTools.h"

#include "doubledBackslashes.h"
#include "encoding.h"
#include "fail.h"

#include <algorithm>

namespace {
	const std::string OUTSIDE_ASCII = "~[\\x80-\\xFF]~";
	const std::string OUTSIDE_ASCII_IN_CLASS = "~\\[(?:\\\\.|[^\\]\\\\])*[\\x80-\\xFF]~";
	const std::string OUTSIDE_ASCII_REPEATED = "~[\\x80-\\xBF][?*+{]~";
	const std::string IGNORES_CASE_INSIDE = "~\\(\\?\\^?[a-zJU]*i[a-zJU-]*[:)]~";
	// No odd backslash before, which would make the next sign or letter another one.
	const std::string UNESCAPED = "(?<!\\\\)(?:\\\\\\\\)*";
	// What can take part of a character when it is read as bytes: a dot, a class of all but some, and the escapes that
	// take what is no digit, no space and so on, or that count bytes over \x7F as blanks, breaks or letters.
	const std::string TAKES_OUTSIDE_ASCII = "~" + UNESCAPED + "(?:\\.|[\\[:]\\^|\\\\[DWSNXRhHvVpP])~";
	// \xE9, \x{E9}, \351 and \o{351}, which name a byte.
	const std::string NAMES_BYTES = "~" + UNESCAPED + "\\\\(?:x[89A-Fa-f][0-9A-Fa-f]|x\\{0*[89A-Fa-f][0-9A-Fa-f]\\}"
		"|[23][0-7][0-7]|o\\{0*[23][0-7][0-7]\\})~";
	// $N, ${N} and \N as a replacement is read, two digits at most without braces,
	// less the escaped \$ and two backslashes.
	const std::string REFERENCE = "~\\\\[\\\\$]|[$\\\\](\\d\\d?)|\\$\\{(\\d+)\\}~";

	std::string wrapped(const std::string& barePattern, const std::string& modifiers) {
		return "~" + barePattern + "~" + modifiers;
	}

	bool compiles(const std::string& barePattern, const std::string& modifiers) {
		return regex::problem(wrapped(barePattern, modifiers)).empty();
	}

	// Whether a pattern holding a character outside ASCII needs it read as one character: it ignores case (without
	// u, PCRE folds only ASCII, so -i 'é' misses É), or the character stands in a class or before a quantifier
	// (without u, [é] is a class of é's two bytes and takes è and ë as well; é+ repeats its last byte).
	bool readsCharacters(const std::string& barePattern, const std::string& modifiers) {
		if(!regex::matches(OUTSIDE_ASCII, barePattern) || !encoding::isUtf8(barePattern)) return false;
		if(text::contains(modifiers, "i")) return true;
		return regex::matches(IGNORES_CASE_INSIDE, barePattern) || regex::matches(OUTSIDE_ASCII_IN_CLASS, barePattern)
			|| regex::matches(OUTSIDE_ASCII_REPEATED, barePattern);
	}

	// Whether the pattern, read in bytes, would take one of é's for a character, or match nothing between the two. One
	// that names bytes means to.
	bool splitsCharacters(const std::string& barePattern, const std::string& modifiers) {
		if(regex::matches(NAMES_BYTES, barePattern)) return false;
		return regex::matches(TAKES_OUTSIDE_ASCII, barePattern) || regex::canMatchEmpty(wrapped(barePattern, modifiers));
	}

	// The modifiers with those that read the text as characters, for a pattern that compiles only so or finds something
	// else in bytes. Any other finds the same in bytes, and sooner.
	std::string withUtf8(const std::string& barePattern, const std::string& modifiers) {
		if(text::contains(modifiers, "u")) return modifiers;
		const bool readsBytes = compiles(barePattern, modifiers);
		std::string reading;
		if(readsCharacters(barePattern, modifiers) || !readsBytes) {
			reading = "uC";
		} else if(splitsCharacters(barePattern, modifiers)) {
			reading = "C";
		}
		if(compiles(barePattern, modifiers + reading)) return modifiers + reading;
		return modifiers;
	}

	long long highestReferencedGroup(const std::string& replacement) {
		long long highest = 0;
		for(const regex::match& reference : regex::all(REFERENCE, replacement)) {
			highest = std::max({highest, text::toInteger(reference[1]), text::toInteger(reference[2])});
		}
		return highest;
	}

	// A first group that took no part gives '' only when a later one did; with none, the match stands for itself.
	const std::string& valueOf(const regex::match& match) {
		const auto tookPart = [](const regex::group& group) { return group.offset >= 0; };
		if(std::any_of(match.groups.begin() + 1, match.groups.end(), tookPart)) return match[1];
		return match[0];
	}
}

std::string regexTools::delimit(const std::string& barePattern, const std::string& modifiers) {
	const std::string wrong = problem(barePattern, modifiers);
	if(!wrong.empty()) {
		fail("bad pattern: " + barePattern + ": " + wrong + doubledBackslashes::badPatternWords(barePattern));
	}
	return wrapped(barePattern, withUtf8(barePattern, modifiers));
}

std::string regexTools::problem(const std::string& barePattern, const std::string& modifiers) {
	if(compiles(barePattern, withUtf8(barePattern, modifiers))) return "";
	return regex::problem(wrapped(barePattern, modifiers));
}

Strings regexTools::matchedValues(const std::string& pattern, std::string_view text) {
	Strings values;
	for(const regex::match& match : regex::all(pattern, text)) values.push_back(valueOf(match));
	return values;
}

bool regexTools::firstValue(const std::string& pattern, std::string_view text, std::string_view& value) {
	thread_local std::vector<std::string_view> groups;
	if(!regex::find(pattern, text, groups)) return false;
	const auto tookPart = [](std::string_view group) { return group.data() != nullptr; };
	value = groups[0];
	if(std::any_of(groups.begin() + 1, groups.end(), tookPart)) value = groups[1];
	return true;
}

void regexTools::requireReferencedGroups(const std::string& barePattern, const std::string& modifiers,
	const std::string& replacement) {
	const long long referenced = highestReferencedGroup(replacement);
	const std::optional<int> captured = captureGroupCount(barePattern, modifiers);
	if(!captured || referenced <= *captured) return;
	const std::string group = "$" + std::to_string(referenced);
	fail("the replacement references group " + group + " but the pattern captures only " + std::to_string(*captured)
		+ " group(s)\n  escape it as \\" + group + " to mean the literal text");
}

std::optional<int> regexTools::captureGroupCount(const std::string& barePattern, const std::string& modifiers) {
	const std::string pattern = wrapped(barePattern, withUtf8(barePattern, modifiers));
	if(!regex::problem(pattern).empty()) return std::nullopt;
	return regex::groupCount(pattern);
}
