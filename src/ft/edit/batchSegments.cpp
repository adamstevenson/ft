#include "batchSegments.h"

#include "boundaryRule.h"
#include "fail.h"
#include "ftReport.h"
#include "process.h"
#include "regex.h"

#include <algorithm>

namespace {
	const Strings COMMANDS = {"replace", "with", "delete"};
	const std::string CLOSING = "closing";
	const std::string BLANKS = "~\\s+~";
	const std::string LINE_RANGE = "~^L([1-9][0-9]*)(?:-([1-9][0-9]*))?$~";
	const std::string LINE_HINT = "~^@([1-9][0-9]*)$~";
	// Past any file's last line, with room to add to it.
	constexpr long long HIGHEST_LINE = 1LL << 60;

	std::string commandNames() {
		return text::join(", ", COMMANDS);
	}

	// Cuts the text at the first separator and answers the trimmed rest after it, '' when it holds none.
	std::string takeAfter(std::string& text, const std::string& separator) {
		const std::size_t position = text.find(separator);
		if(position == text::npos) return "";
		const std::string rest = text::trim(std::string_view(text).substr(position + separator.size()));
		text = text.substr(0, position);
		return rest;
	}

	lineAddress addressOf(const regex::match& range) {
		const long long start = std::min(text::toInteger(range[1]), HIGHEST_LINE);
		if(!range.has(2)) return {start, start};
		return {start, std::min(text::toInteger(range[2]), HIGHEST_LINE)};
	}

	void readHint(batchSegment& segment, const std::string& given, const std::string& line) {
		const std::optional<regex::match> hint = regex::first(LINE_HINT, given);
		if(segment.directive == "with" || !hint) {
			fail("bad line hint '" + given + "' — use @<line> with a 1-based line number: '" + line + "'");
		}
		segment.hint = std::min(text::toInteger((*hint)[1]), HIGHEST_LINE);
	}

	// "@120", "all", "re", "re all", "re @120" or "L10-20" after the command.
	void readArgument(batchSegment& segment, const std::string& argument, const std::string& line) {
		Strings tokens = regex::split(BLANKS, argument);
		const std::string head = tokens[0];
		tokens.erase(tokens.begin());
		if(head == "re") {
			segment.isRegex = true;
			segment.takesEveryMatch = !tokens.empty() && tokens[0] == "all";
			const bool hasHint = !tokens.empty() && text::startsWith(tokens[0], "@");
			if(hasHint) readHint(segment, tokens[0], line);
			if(segment.takesEveryMatch || hasHint) tokens.erase(tokens.begin());
		} else if(head == "all") {
			segment.takesEveryMatch = true;
		} else if(const std::optional<regex::match> range = regex::first(LINE_RANGE, head)) {
			segment.address = addressOf(*range);
		} else if(text::startsWith(head, "@")) {
			readHint(segment, head, line);
		} else {
			fail("bad argument '" + argument + "' for '" + segment.directive
				+ "' — use @<line>, all, re [all | @<line>], or L<start>[-<end>]: '" + line + "'");
		}
		if(!tokens.empty()) fail("unexpected extra tokens in '" + argument + "': '" + line + "'");
	}

	// A command may be kept to some of the files: "replace in *.php".
	batchSegment parseCommand(std::string command, const std::string& line) {
		const bool hasFilter = text::contains(command, " in ");
		const std::string filter = takeAfter(command, " in ");
		if(hasFilter && filter.empty()) fail("'in' needs a file name or glob: '" + line + "'");
		command = text::trim(command);
		const std::string argument = takeAfter(command, " ");
		if(!text::isOneOf(command, COMMANDS)) fail("unknown command '" + command + "' — use one of: " + commandNames());
		batchSegment segment{command, filter};
		if(!argument.empty()) readArgument(segment, argument, line);
		return segment;
	}

	// The command of a boundary line; nothing for a line that is not one. The boundary alone is the closing line of
	// the MIME habit and never starts an edit, which always names its command.
	std::optional<batchSegment> commandOf(const std::string& line, const std::string& boundary) {
		if(line == boundary) return batchSegment{CLOSING, ""};
		if(!text::startsWith(line, boundary + " ")) return std::nullopt;
		const std::string command = text::trim(line.substr(boundary.size()));
		if(command.empty()) fail("boundary line '" + line + "' has no command — use one of: " + commandNames());
		return parseCommand(command, line);
	}

	// Lines after the closing boundary are usually a second batch pasted into the call, which must not be lost
	// unseen.
	void requireNothingAfter(const Strings& lines, std::size_t closing, const std::string& boundary) {
		const Strings rest(lines.begin() + static_cast<std::ptrdiff_t>(closing) + 1, lines.end());
		if(text::trim(text::join("", rest)).empty()) return;
		fail("content follows the closing boundary '" + boundary + "' — one batch per call; the "
			+ std::to_string(rest.size())
			+ " trailing line(s) would be ignored");
	}

	std::vector<batchSegment> split(const Strings& lines, const std::string& boundary, const batchSegment& first) {
		std::vector<batchSegment> segments = {first};
		Strings current;
		const std::size_t lineCount = lines.size();
		for(std::size_t index = 0; index < lineCount; index++) {
			const std::optional<batchSegment> next = commandOf(lines[index], boundary);
			if(!next) {
				current.push_back(lines[index]);
				continue;
			}
			segments.back().text = text::join("\n", current);
			current.clear();
			if(next->directive == CLOSING) {
				requireNothingAfter(lines, index, boundary);
				return segments;
			}
			segments.push_back(*next);
		}
		segments.back().text = text::join("\n", current);
		return segments;
	}

	// A short boundary that also occurs in the content is one cause of a batch that does not parse, so the error
	// says so and stands as it is.
	[[noreturn]] void failToParse(const ftError& error, const std::string& boundary) {
		if(boundary.size() >= boundaryRule::MINIMUM_LENGTH) fail(error.message, error.exitCode);
		fail(error.message + "\n  (the boundary '" + boundary + "' is under " + std::to_string(boundaryRule::MINIMUM_LENGTH)
			+ " characters — if it also appears in your content that could be the cause; prefer "
				+ boundaryRule::suggest() + ")", error.exitCode);
	}

	// The lines from the first that is not empty. CRLF would hide a boundary line behind its CR and pass it on as
	// content.
	Strings linesFromInput() {
		const std::string input = text::trimLeft(text::replace("\r\n", "\n", console::input()), "\n");
		if(input.empty()) fail("no batch on stdin");
		return text::split("\n", input);
	}
}

std::vector<batchSegment> batchSegments::read() {
	Strings lines = linesFromInput();
	std::string command = text::trim(lines[0]);
	lines.erase(lines.begin());
	if(command.empty()) fail("the first line must declare a boundary");
	const std::string declaration = command;
	const std::size_t space = declaration.find(' ');
	const std::string boundary = declaration.substr(0, space);
	if(space == text::npos) {
		boundaryRule::require(boundary);
		fail("the first line declares the boundary AND its command: '<boundary> <command>'.\n  commands: " + commandNames());
	}
	if(!lines.empty() && lines.back().empty()) lines.pop_back();
	std::vector<batchSegment> segments;
	const std::optional<ftError> error = failureOf([&]() {
		segments = split(lines, boundary, parseCommand(takeAfter(command, " "), declaration));
	});
	if(error) failToParse(*error, boundary);
	if(boundary.size() < boundaryRule::MINIMUM_LENGTH) {
		ftReport::note("boundary '" + boundary + "' is shorter than " + std::to_string(boundaryRule::MINIMUM_LENGTH)
			+ " characters — accepted because it parses cleanly; prefer " + boundaryRule::suggest());
	}
	return segments;
}

std::vector<batchSegment> batchSegments::forFile(const std::vector<batchSegment>& segments, const std::string& path,
	const batchScope& scope) {
	std::vector<batchSegment> kept;
	bool isLeftOut = false;
	for(const batchSegment& segment : segments) {
		const bool isWith = segment.directive == "with";
		if(!isWith) isLeftOut = !scope.takes(segment.filter, path);
		if(!isLeftOut) kept.push_back(segment);
		if(isWith) isLeftOut = false;
	}
	return kept;
}

void batchSegments::requireFiltersUsed(const std::vector<batchSegment>& segments, const batchScope& scope) {
	for(const batchSegment& segment : segments) {
		if(scope.takesAny(segment.filter)) continue;
		fail("no file matches the filter '" + segment.filter + "' — check the name or glob");
	}
}
