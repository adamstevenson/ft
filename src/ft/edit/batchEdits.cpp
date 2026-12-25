#include "batchEdits.h"

#include "anchorResolver.h"
#include "fail.h"
#include "lineIndent.h"
#include "matchingLines.h"
#include "nameExpander.h"
#include "partIndent.h"
#include "wording.h"

#include <algorithm>

namespace {
	// Each is moved along by every edit after it; past so many none is followed.
	constexpr std::size_t MOST_WRITTEN = 1000;
	constexpr std::size_t MOST_SITES = 100;

	bool hasNewlineAt(const std::string& content, std::size_t offset) {
		return offset < content.size() && content[offset] == '\n';
	}

	// Takes an edit that deletes an anchor on to all that goes with it.
	textEdit deletionOf(const std::string& content, textEdit edit) {
		edit.isDeletion = true;
		// An anchor pasted without its indentation still sits alone on the line; its indentation goes too, so no line
		// of blanks is left where the text was.
		const std::optional<std::string_view> indent = lineIndent::before(content, edit.offset);
		const bool endsLine = edit.end() == content.size() || hasNewlineAt(content, edit.end())
			|| hasNewlineAt(content, edit.end() - 1);
		if(endsLine && indent) {
			edit.length += indent->size();
			edit.offset -= indent->size();
		}
		// A block that starts a line takes its line ending with it. An anchor that ends with its own newline has taken
		// it: the next character then belongs to the following line, often the blank one between two blocks.
		const bool startsLine = indent && (endsLine || indent->empty());
		const bool endsWithNewline = edit.length > 0 && hasNewlineAt(content, edit.end() - 1);
		if(startsLine && !endsWithNewline && hasNewlineAt(content, edit.end())) edit.length++;
		return edit;
	}

	// The edit without what it holds before this place. One taken back to the start of its line may reach over the match
	// before it.
	textEdit cutBefore(textEdit edit, std::size_t place) {
		const std::size_t end = edit.end();
		edit.offset = std::max(edit.offset, place);
		edit.length = end - edit.offset;
		return edit;
	}

	// Everything that follows takes the edits in the order of their places, and text that two of them held would be
	// written twice.
	void requireApart(const std::vector<textEdit>& edits) {
		const auto overlap = [](const textEdit& edit, const textEdit& next) { return next.offset < edit.end(); };
		if(std::ranges::adjacent_find(edits, overlap) == edits.end()) return;
		fail("two matches overlap, so not each of them can be edited; give the text of one as the anchor", FT_NO_MATCH);
	}

	textEdit editLines(const std::string& content, const batchSegment& segment, const lineAddress& address,
		const std::string& replacement) {
		const std::size_t offset = lineHistory::offsetOf(content, address.start);
		textEdit edit{offset, lineHistory::offsetOf(content, address.end + 1) - offset, ""};
		edit.isDeletion = segment.directive == "delete";
		if(edit.isDeletion) return edit;
		edit.replacement = replacement;
		if(hasNewlineAt(content, edit.end() - 1)) edit.replacement += '\n';
		return edit;
	}

	// Removing a block must not leave a doubled blank line where the block was what kept two apart. After each run of
	// deletions that touch, a blank line above and below becomes one. Answers whether any did.
	bool absorbDoubledBlanks(const std::string& content, std::vector<textEdit>& edits) {
		bool hasAbsorbed = false;
		const std::size_t editCount = edits.size();
		for(std::size_t index = 0; index < editCount; index++) {
			if(!edits[index].isDeletion) continue;
			const std::size_t runStart = edits[index].offset;
			while(index + 1 < editCount && edits[index + 1].isDeletion && edits[index + 1].offset == edits[index].end()) index++;
			const bool hasBlankAbove = runStart >= 1 && hasNewlineAt(content, runStart - 1)
				&& (runStart == 1 || hasNewlineAt(content, runStart - 2));
			if(!hasBlankAbove || !hasNewlineAt(content, edits[index].end())) continue;
			edits[index].length++;
			hasAbsorbed = true;
		}
		return hasAbsorbed;
	}

	bool namesLine(const batchSegment& segment) {
		return segment.address || segment.hint;
	}

	struct failure {
		std::size_t number;
		ftError error;
	};

	// Names every edit that failed, so the retry fixes those and resends, instead of the whole batch being put
	// together again from memory, which is where edits get lost.
	[[noreturn]] void refuse(const std::vector<failure>& failures, std::size_t total) {
		if(total == 1) fail(failures[0].error.message, failures[0].error.exitCode);
		const std::string resolved = std::to_string(total - failures.size());
		// What to resend is said in full: "2 of 3 resolved" was read as two done, and only the third was sent again.
		std::string message = "batch refused — " + resolved + " of " + std::to_string(total) + " anchors resolved; "
			"nothing was written, the "
			+ resolved + " that resolved included. Fix the anchor(s) named below "
				"and resend this file with ALL " + std::to_string(total) + " ops";
		for(const failure& failed : failures) message += "\n  #" + std::to_string(failed.number) + " " + failed.error.message;
		fail(message, FT_NO_MATCH);
	}
}

bool batchEdits::nameLines(const std::vector<batchSegment>& segments) {
	return std::any_of(segments.begin(), segments.end(), namesLine);
}

// The text gets room for what the edits add, since to grow it would hold it twice.
batchEdits::batchEdits(const std::string& original, lineHistory lines,
	const std::vector<batchSegment>& segments, const std::string& path, const flagValues& flags)
	: original(original), path(path), flags(flags), needsLines(lines.hasCrlf() || nameLines(segments)),
		result{"", std::move(lines), 0, {}, {}, ""}, checks(original) {
	std::size_t room = original.size();
	for(const batchSegment& segment : segments) room += segment.text.size();
	result.updated.reserve(room);
	result.updated = original;
}

batchEdits::outcome batchEdits::apply(const std::string& original, lineHistory lines,
	const std::vector<batchSegment>& segments, const std::string& path, const flagValues& flags) {
	batchEdits edits(original, std::move(lines), segments, path, flags);
	const std::vector<command> commands = commandsIn(segments);
	std::vector<failure> failures;
	std::size_t number = 0;
	for(const command& given : commands) {
		number++;
		const std::optional<ftError> error = failureOf([&]() { edits.run(given, number); });
		if(error) failures.push_back({number, *error});
	}
	if(!failures.empty()) refuse(failures, number);
	edits.result.checks = edits.checks.wordsFor(edits.result.updated);
	const Strings leftBehind = renamedIn(segments).wordsFor(original, edits.result.updated);
	edits.result.checks.insert(edits.result.checks.end(), leftBehind.begin(), leftBehind.end());
	edits.result.landed = edits.landed.words(edits.result.updated);
	edits.noteTakenBlanks();
	return std::move(edits.result);
}

std::string batchEdits::habitWords(const std::string& original, const std::vector<batchSegment>& segments) {
	std::string words;
	std::size_t number = 0;
	for(const command& given : commandsIn(segments)) {
		number++;
		for(const habitBreak& found : editChecks::habitsBroken(given.replacement, original)) {
			words += "\n  #" + std::to_string(number) + " besides that: " + found.words(given.replacement, found.at);
		}
	}
	return words;
}

std::vector<batchEdits::command> batchEdits::commandsIn(const std::vector<batchSegment>& segments) {
	std::vector<command> commands;
	const std::size_t segmentCount = segments.size();
	for(std::size_t index = 0; index < segmentCount; index++) {
		const batchSegment& segment = segments[index];
		if(segment.directive == "delete") {
			commands.push_back({segment, ""});
			continue;
		}
		if(segment.directive != "replace") {
			fail("unknown batch directive '" + segment.directive + "' — use replace or delete");
		}
		const bool isLast = index + 1 == segmentCount;
		const bool hasWith = !isLast && segments[index + 1].directive == "with";
		if(segment.address && !hasWith) {
			// A replace by line number has no anchor to tell from its replacement, so its own text is the replacement.
			commands.push_back({segment, segment.text});
			continue;
		}
		if(!hasWith) {
			fail("unpaired segment: the 'replace' anchor has no '<boundary> with' section after it "
				"(a LINE-addressed replace may omit"
				" 'with' — put the replacement right after 'replace L<start>[-<end>]')");
		}
		index++;
		commands.push_back({segment, segments[index].text});
	}
	return commands;
}

void batchEdits::run(const command& command, std::size_t number) {
	std::vector<textEdit> edits = resolved(command, number);
	for(textEdit& edit : edits) edit.replacement = nameExpander::apply(edit.replacement, path, flags);
	if(absorbDoubledBlanks(result.updated, edits)) blankTakers.push_back("#" + std::to_string(number));
	requireApart(edits);
	checks.add(command.segment, number, result.updated, edits);
	landed.add(command.segment, edits);
	rememberWritten(edits);
	if(needsLines) result.lines.change(result.updated, edits, command.segment.address.has_value());
	splice(edits);
	result.editCount += static_cast<long long>(edits.size());
}

std::vector<textEdit> batchEdits::resolved(const command& command, std::size_t number) {
	const std::string& content = result.updated;
	const batchSegment& segment = command.segment;
	if(segment.address) {
		return {editLines(content, segment, result.lines.placeOf(*segment.address), command.replacement)};
	}
	std::optional<lineHint> hint;
	if(segment.hint) hint = lineHint{*segment.hint, result.lines.placeOf(*segment.hint)};
	if(segment.isRegex) return matchingLines::editsOf(content, segment, command.replacement, hint);
	if(segment.takesEveryMatch) return everyOccurrence(command);
	return {editAt(siteOf(segment.text, hint, number), command)};
}

textEdit batchEdits::editAt(std::size_t offset, const command& command) const {
	const textEdit edit{offset, command.segment.text.size(), command.replacement};
	// A replace with nothing is a removal, and leaves the same spacing behind as a delete.
	if(command.replacement.empty()) return deletionOf(result.updated, edit);
	const std::string refusal = partIndent::refusal(result.updated, edit);
	if(!refusal.empty()) fail(refusal, FT_NO_MATCH);
	return edit;
}

std::vector<textEdit> batchEdits::everyOccurrence(const command& command) const {
	const std::string& anchor = command.segment.text;
	std::size_t offset = text::npos;
	if(!anchor.empty()) offset = result.updated.find(anchor);
	// Refused with what a single anchor that is not there gets.
	if(offset == text::npos) anchorResolver::resolve(result.updated, anchor, std::nullopt);
	std::vector<textEdit> edits;
	std::size_t takenTo = 0;
	while(offset != text::npos) {
		edits.push_back(cutBefore(editAt(offset, command), takenTo));
		takenTo = edits.back().end();
		offset = result.updated.find(anchor, takenTo);
	}
	return edits;
}

// An anchor that is ambiguous only since an earlier edit wrote it once more means the text that was there before: a
// block is moved by writing it at the new place and deleting it at the old.
std::size_t batchEdits::siteOf(const std::string& anchor, const std::optional<lineHint>& hint, std::size_t number) {
	std::size_t site = 0;
	const std::optional<ftError> error = failureOf([&]() {
		site = anchorResolver::resolve(result.updated, anchor, hint);
	});
	if(!error) return site;
	std::optional<std::size_t> untouched;
	if(!hint && text::countOf(original, anchor) == 1) untouched = onlyUntouchedSite(anchor);
	if(!untouched) fail(error->message, error->exitCode);
	result.notes.push_back("edit #" + std::to_string(number) + ": an earlier edit of this call wrote its anchor once "
		"more, so the place that was in the file before was taken");
	return *untouched;
}

std::optional<std::size_t> batchEdits::onlyUntouchedSite(const std::string& anchor) const {
	if(anchor.empty() || written.empty() || written.size() == MOST_WRITTEN) return std::nullopt;
	std::optional<std::size_t> found;
	std::size_t seen = 0;
	std::size_t offset = result.updated.find(anchor);
	while(offset != text::npos) {
		if(++seen > MOST_SITES) return std::nullopt;
		const editPlace site{offset, offset + anchor.size()};
		if(std::ranges::none_of(written, [&](const editPlace& place) { return place.overlaps(site); })) {
			if(found) return std::nullopt;
			found = offset;
		}
		offset = result.updated.find(anchor, offset + 1);
	}
	return found;
}

void batchEdits::rememberWritten(const std::vector<textEdit>& edits) {
	if(written.size() == MOST_WRITTEN) return;
	for(editPlace& place : written) place.moveAlong(edits);
	for(const editPlace& place : editPlace::of(edits)) {
		if(place.end > place.start && written.size() < MOST_WRITTEN) written.push_back(place);
	}
}

// Measured: a model that found the blank line gone, untold, put one back where none was missing.
void batchEdits::noteTakenBlanks() {
	if(blankTakers.empty()) return;
	std::string takers = "edit ";
	if(blankTakers.size() > 1) takers = "edits ";
	result.notes.push_back(takers + briefList::joined(blankTakers) + " took the blank line below along, so that one is "
		"left where two would have met");
}

leftNames batchEdits::renamedIn(const std::vector<batchSegment>& segments) {
	leftNames renamed;
	std::size_t number = 0;
	for(const command& given : commandsIn(segments)) {
		number++;
		std::string anchor = given.segment.text;
		if(given.segment.address || given.segment.isRegex) anchor = "";
		renamed.add(anchor, given.replacement, number);
	}
	return renamed;
}

// The edits are in the order of their places and do not overlap.
void batchEdits::splice(const std::vector<textEdit>& edits) {
	// In place, since a batch may hold thousands of these.
	if(edits.size() == 1) {
		result.updated.replace(edits[0].offset, edits[0].length, edits[0].replacement);
		return;
	}
	std::string spliced;
	std::size_t copied = 0;
	for(const textEdit& edit : edits) {
		spliced.append(result.updated, copied, edit.offset - copied);
		spliced += edit.replacement;
		copied = edit.end();
	}
	spliced.append(result.updated, copied);
	result.updated = std::move(spliced);
}
