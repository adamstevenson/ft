#include "editChecks.h"

#include "braceSpacing.h"
#include "doubledBlank.h"
#include "doubledEscape.h"
#include "doubledJoin.h"
#include "joinedBlocks.h"
#include "lostBlank.h"
#include "lostIndent.h"
#include "lostSlashEscape.h"
#include "movedLines.h"
#include "partIndent.h"
#include "regex.h"
#include "strayBlank.h"
#include "text.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	// A pattern over a whole file can go wrong on each of its lines.
	constexpr std::size_t MOST_CHECKS = 10;
	constexpr std::size_t LINE_CLIP = 60;
	// $1, ${1} and \1, which a pattern's replacement fills in elsewhere, and the \x{A0} and \u00a0 of a pattern.
	const std::string REFERENCE = "~\\$\\d|\\$\\{\\d+\\}|\\\\\\d|\\\\(?:x\\{([0-9A-Fa-f]{1,4})\\}|u([0-9A-Fa-f]{4}))~";

	// How far beside a place its slip may show: two line breaks.
	constexpr std::size_t BESIDE = 2;

	std::string_view removedBy(const std::string& content, const textEdit& edit) {
		return std::string_view(content).substr(edit.offset, edit.length);
	}

	bool changesNothing(const std::string& content, const textEdit& edit) {
		return removedBy(content, edit) == edit.replacement;
	}

	bool isBeside(const textEdit& edit, const editPlace& place) {
		return edit.offset <= place.end + BESIDE && edit.end() + BESIDE >= place.start;
	}

	bool writesOver(const textEdit& edit, std::size_t place) {
		return edit.offset < place && place < edit.end();
	}

	std::string moveWords(const std::string& content, const textEdit& edit) {
		const std::string words = movedLines::words(removedBy(content, edit), edit.replacement);
		if(words.empty()) return "";
		return words + "; if the change did not ask for a move, keep them where they were";
	}

	// A pattern takes a whole line, and nothing in its place leaves the line there with nothing on it.
	std::string emptiedWords(const std::string& content, const textEdit& edit, const std::string& others) {
		const std::string_view removed = text::trimmed(removedBy(content, edit));
		if(!text::trimmed(edit.replacement).empty() || removed.empty()) return "";
		if(edit.offset > 0 && content[edit.offset - 1] != '\n') return "";
		if(edit.end() < content.size() && content[edit.end()] != '\n') return "";
		return "it left this line empty, where '" + utf8Text::clipped(removed, LINE_CLIP) + "' stood" + others
			+ "; op=delete takes the line out";
	}

	// Measured: two models wrote 12$1 and \x{A0} into a file so, and found it only in its bytes.
	std::string referenceWords(const std::string& content, const textEdit& edit) {
		const std::optional<regex::match> found = regex::first(REFERENCE, edit.replacement);
		if(!found || text::contains(removedBy(content, edit), (*found)[0])) return "";
		std::string instead = toolMentions::advice("; ft_replace with regex=true fills groups in");
		const std::string code = (*found)[1] + (*found)[2];
		if(!code.empty()) {
			instead = "; for the character itself write \\u" + text::lower(text::padLeft(code, 4, '0')) + " in the JSON";
		}
		return "'" + (*found)[0] + "' was written as it stands, since 'with' is no pattern" + instead;
	}
}

void editChecks::add(const batchSegment& segment, std::size_t number, const std::string& content,
	const std::vector<textEdit>& edits) {
	for(check& found : checks) found.follow(edits);
	const bool isDeletion = segment.directive == "delete";
	const std::vector<editPlace> places = editPlace::of(edits);
	if(!isDeletion && std::ranges::all_of(edits, [&](const textEdit& edit) { return changesNothing(content, edit); })) {
		keep({number, "nothing changed: the replacement is the same text as the anchor", places[0]});
		return;
	}
	if(!isDeletion && edits.size() == 1) lookForMove(number, content, edits[0]);
	if(!isDeletion && segment.isRegex) {
		lookForEmptiedLines(number, content, edits);
		lookForSlip(number, content, edits[0], places[0], referenceWords);
	}
	if(isDeletion) {
		lookAtDeletions(number, content, edits, places);
	} else {
		lookAtReplacements(number, content, edits, places);
	}
}

Strings editChecks::wordsFor(const std::string& updated) const {
	Strings listed;
	for(const check& found : checks) {
		const std::string words = found.wordsIn(updated);
		if(words.empty()) continue;
		listed.push_back(found.place.linesIn(updated) + " edit #" + std::to_string(found.number) + found.joint + words);
	}
	if(unlisted > 0) listed.push_back(std::to_string(unlisted) + " more of these are not listed");
	return listed;
}

std::vector<habitBreak> editChecks::habitsBroken(const std::string& written, const std::string& original) {
	std::vector<habitBreak> broken;
	for(const std::optional<habitBreak>& found : {braceSpacing::in(written, original),
		doubledEscape::in(written, original)}) {
		if(found) broken.push_back(*found);
	}
	return broken;
}

void editChecks::check::follow(const std::vector<textEdit>& edits) {
	for(const textEdit& edit : edits) {
		isTouched = isTouched || isBeside(edit, place);
		isLost = isLost || writesOver(edit, place.start) || writesOver(edit, place.end);
	}
	place.moveAlong(edits);
}

std::string editChecks::check::wordsIn(const std::string& updated) const {
	if(habit) return habit->words(updated, place.start);
	if(!test || !isTouched) return words;
	if(isLost) return "";
	// As if the edit had written what stands in its place now.
	const textEdit edit{place.start, removed.size(), updated.substr(place.start, place.end - place.start)};
	return test(updated.substr(0, place.start) + removed + updated.substr(place.end), edit);
}

void editChecks::keep(check found) {
	if(checks.size() == MOST_CHECKS) {
		unlisted++;
		return;
	}
	checks.push_back(std::move(found));
}

void editChecks::lookForSlip(std::size_t number, const std::string& content, const textEdit& edit,
	const editPlace& place, const slipTest& test) {
	const std::string words = test(content, edit);
	if(!words.empty()) keep({number, words, place, std::nullopt, test, std::string(removedBy(content, edit))});
}

void editChecks::lookAtDeletions(std::size_t number, const std::string& content, const std::vector<textEdit>& edits,
	const std::vector<editPlace>& places) {
	const std::size_t count = edits.size();
	for(std::size_t index = 0; index < count; index++) {
		lookForSlip(number, content, edits[index], places[index], joinedBlocks::words);
	}
}

// Every edit of a command writes the same text, and there may be thousands: what takes a pass over the file is worked
// out once.
void editChecks::lookAtReplacements(std::size_t number, const std::string& content, const std::vector<textEdit>& edits,
	const std::vector<editPlace>& places) {
	const std::vector<habitBreak> broken = habitsBroken(edits[0].replacement, original);
	doubledBlank doubled(content, original);
	const slipTest doubledAgain = [&file = original](const std::string& now, const textEdit& edit) {
		return doubledBlank(now, file).words(edit);
	};
	const std::vector<slipTest> tests = {doubledJoin::words, lostBlank::words, lostIndent::words, partIndent::words,
		strayBlank::words, lostSlashEscape::words};
	const std::size_t count = edits.size();
	for(std::size_t index = 0; index < count; index++) {
		const textEdit& edit = edits[index];
		const editPlace& place = places[index];
		for(const habitBreak& found : broken) {
			keep({number, "", {place.start + found.at, place.start + found.at}, found});
		}
		const std::string blanks = doubled.words(edit);
		if(!blanks.empty()) {
			keep({number, blanks, place, std::nullopt, doubledAgain, std::string(removedBy(content, edit))});
		}
		for(const slipTest& test : tests) lookForSlip(number, content, edit, place, test);
	}
}

void editChecks::lookForMove(std::size_t number, const std::string& content, const textEdit& edit) {
	if(hasMove) return;
	const std::string words = moveWords(content, edit);
	if(words.empty()) return;
	hasMove = true;
	keep({number, words, {edit.offset, edit.offset + edit.replacement.size()}, std::nullopt, moveWords,
		std::string(removedBy(content, edit)), " "});
}

void editChecks::lookForEmptiedLines(std::size_t number, const std::string& content,
	const std::vector<textEdit>& edits) {
	std::string others;
	if(edits.size() > 1) {
		others = ", and " + quantity::of(edits.size() - 1, "other line", "other lines") + " as well";
	}
	lookForSlip(number, content, edits[0], editPlace::of(edits)[0],
		[others](const std::string& now, const textEdit& edit) { return emptiedWords(now, edit, others); });
}
