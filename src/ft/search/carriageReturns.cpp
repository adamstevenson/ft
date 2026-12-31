#include "carriageReturns.h"

#include "regex.h"
#include "searchTargets.h"
#include "toolMentions.h"
#include "wording.h"

namespace {
	// Those a pattern also matches without: in [^\r\n], and in \r? or \r*. Any other escape is passed over whole, so that
	// neither the r? of \\r? nor the [^ of \[^ is taken for one.
	const std::string OPTIONAL = R"(~\[\^(?:\\.|[^\]\\])*\]|\\r[?*]|\\.(*SKIP)(*FAIL)~s)";
	// The character itself, and each way to write it.
	const std::string CARRIAGE_RETURN = R"(~\r|(?<!\\)(?:\\\\)*\\(?:r|x0?d|x\{0*d\}|015)~i)";
	// A set of characters and any other escape are passed over whole.
	const std::string LINE_ENDING = R"re(~(?:\[(?:\\.|[^\]\\])*\]|\\(?!r\\n).)(*SKIP)(*FAIL)|\\r\\n|\r\n~s)re";

	bool hasOneAtALineEnd(byteStream& stream) {
		std::string_view line;
		while(stream.nextLine(line)) {
			if(line.ends_with("\r\n")) return true;
		}
		return false;
	}
}

bool carriageReturns::areSoughtBy(const std::string& pattern, const std::string&) {
	// What is left is only looked through: with a set gone and its quantifier still there it is no pattern any more. The
	// space keeps the text on both sides of what is cut from being read as one escape.
	return regex::matches(CARRIAGE_RETURN, regex::replace(OPTIONAL, " ", pattern));
}

std::string carriageReturns::words(const searchTargets& targets) {
	Strings found;
	for(const std::string& path : targets.paths()) {
		if(hasOneAtALineEnd(*targets.open(path))) found.push_back(path);
	}
	if(found.empty()) return "";
	std::string end = " ends its lines";
	if(found.size() > 1) end = " end their lines";
	return briefList::ofPaths(found) + end
		+ " in \\r\\n, which ft keeps apart from the text, so a \\r there is never found"
		+ toolMentions::advice("; ft_encoding to_lf=true takes every one out");
}

std::string carriageReturns::readAsNewlines(const std::string& pattern) {
	return regex::replace(LINE_ENDING, "\\\\n", pattern);
}
