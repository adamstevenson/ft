#include "editGuards.h"

#include "editAdvice.h"
#include "encoding.h"
#include "fail.h"
#include "fileFormats.h"
#include "files.h"
#include "guardLimit.h"
#include "legacyCharset.h"
#include "nearMatch.h"
#include "pathKind.h"
#include "toolMentions.h"
#include "wallClock.h"

#include <algorithm>

namespace {
	constexpr std::size_t MOST_DIAGNOSED_FILES = 3;
	constexpr std::size_t MOST_SITES = 8;
	constexpr long long RECENT_SECONDS = 300;
	constexpr std::string_view ESCAPED_LESS = "&lt;";

	bool isWorthReading(const std::string& path) {
		return files::isFile(path) && files::size(path) <= guardLimit::LARGEST_FILE;
	}

	// A file as the search text is given: one in a single-byte charset is searched in that, so it is compared in UTF-8.
	std::string searchedText(const std::string& path, const std::string& search) {
		const std::string bytes = files::read(path).value_or("");
		const std::string charset = legacyCharset::ofFile(path);
		if(charset.empty() || !encoding::isUtf8(search)) return bytes;
		const std::string decoded = legacyCharset::toUtf8(bytes, charset);
		if(decoded.empty()) return bytes;
		return decoded;
	}

	// Whether the content starts with "&lt;?" and the file would be PHP with "<?" there. In a page or a text the entity
	// is as it should be.
	bool hasEscapedTag(const std::string& path, std::string_view content) {
		content = encoding::withoutMark(content);
		if(!content.starts_with("&lt;?")) return false;
		const std::string unescaped = "<" + std::string(content.substr(ESCAPED_LESS.size()));
		return &fileFormats::of(path, unescaped) == &fileFormats::of("a.php", unescaped);
	}

	std::string problemIn(const std::string& path, std::string_view content) {
		// A model writing "<?php" into a tool argument sometimes emits the HTML entity instead, and php -l passes the
		// result, which is all inline HTML.
		if(hasEscapedTag(path, content)) {
			return "the content starts with the HTML entity \"&lt;?\" where PHP needs a literal \"<?php\""
				" — the opening tag was HTML-escaped; send it unescaped";
		}
		return fileFormats::of(path, content).syntax().problemIn(path, content);
	}

	// A miss on a file that was just written is usually the caller's own earlier edit having moved the text out
	// from under the anchor.
	std::string recentEditHint(const std::string& path) {
		const long long age = wallClock::now() - files::modified(path);
		// Below 0 for a file that comes from a machine whose clock is ahead.
		if(age < 0 || age > RECENT_SECONDS) return "";
		return "\n  this file was modified " + std::to_string(age) + "s ago — if that was an earlier edit of yours,"
			" the anchor may be stale" + toolMentions::advice("; ft batch applies several edits against one snapshot");
	}
}

void editGuards::requireParses(const std::string& path, std::string_view content,
	const std::string& name, const flagValues& flags) {
	if(flags.has("--allow-invalid")) return;
	const std::string problem = problemIn(path, content);
	if(problem.empty()) return;
	fail("refusing to write — the " + name + " would not parse: " + problem
		+ "\n  nothing was written; " + editAdvice::WRITE_ANYWAY.onCommandLine);
}

void editGuards::requireResultParses(const std::string& path, const std::string& resultPath,
	const flagValues& flags) {
	if(flags.has("--allow-invalid") || files::size(resultPath) > guardLimit::LARGEST_FILE) return;
	const std::optional<std::string> result = files::read(resultPath);
	if(!result) fail("cannot read the result for " + path + " to check it: " + files::lastProblem());
	requireParses(path, *result, "result for " + path, flags);
}

void editGuards::requireWritable(const std::string& path) {
	const std::optional<struct stat> status = files::status(path);
	if(!status || files::isWritable(path)) return;
	fail("refusing to write a read-only file: " + path + "\n  permissions are "
		+ text::format("%04o", static_cast<unsigned>(pathKind::modeOf(*status)))
			+ " — chmod it first if the edit is intended");
}

std::string editGuards::diagnoseMiss(const Strings& paths, const std::string& search) {
	if(search.empty()) return "";
	std::string message;
	const std::size_t diagnosed = std::min(paths.size(), MOST_DIAGNOSED_FILES);
	for(std::size_t index = 0; index < diagnosed; index++) {
		const std::string& path = paths[index];
		if(!isWorthReading(path)) continue;
		const std::string reason = nearMatch::explain(searchedText(path, search), search);
		if(reason.empty()) continue;
		message += "\n  ";
		if(paths.size() > 1) message += files::nameOf(path) + ": ";
		message += reason;
	}
	if(paths.size() == 1) message += recentEditHint(paths[0]);
	return message;
}

std::string editGuards::matchSites(const Strings& paths, const std::string& search) {
	if(paths.size() != 1 || search.empty() || !isWorthReading(paths[0])) return "";
	const std::string content = searchedText(paths[0], search);
	Strings lines;
	std::size_t position = content.find(search);
	while(position != text::npos && lines.size() < MOST_SITES) {
		lines.push_back(std::to_string(text::countOf(std::string_view(content).substr(0, position), "\n") + 1));
		position = content.find(search, position + search.size());
	}
	if(lines.empty()) return "";
	return "\n  matches are at line(s) " + text::join(", ", lines);
}
