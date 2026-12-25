#include "fileComparison.h"

#include "archiveKind.h"
#include "byteCauses.h"
#include "decodedFile.h"
#include "fail.h"
#include "ftReport.h"
#include "json.h"
#include "regex.h"
#include "structuredDiff.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t CLIP = 300;
	// How much of a changed line is shown before the first byte that differs, where that one lies past the clip.
	constexpr std::size_t SHOWN_BEFORE = 40;
	// The first lines of a unified diff name the files.
	constexpr std::size_t HEADER_LINES = 2;
	// Files in which the indentation of a line says what it belongs to.
	const std::string INDENTED_NAME = "~\\.(?:ya?ml|py[iw]?|mk|sass|styl|pug|haml|slim|coffee|nim|hs|fs)$|"
		"(?:^|/)(?:GNU)?makefile$~i";

	std::string firstDifferingByte(const std::string& left, const std::string& right) {
		const auto [inLeft, inRight] = std::mismatch(left.begin(), left.end(), right.begin(), right.end());
		return std::to_string(inLeft - left.begin() + 1);
	}

	// Two archives' bytes say nothing of what they hold, which ft_archive compares.
	void noteArchives(const std::string& left, const std::string& right) {
		if(archiveKind::recognised(left).empty() || archiveKind::recognised(right).empty()) return;
		ftReport::note(toolMentions::advice("ft_archive action=\"compare\" archive=" + Json(left).plain() + " against="
			+ Json(right).plain() + " lists what differs inside them"));
	}

	// The lines of a unified diff as they are shown, clipped. The first line taken out of a place goes with the first
	// one put in there, and so on: two that read the same up to the clip are shown from where they differ.
	class clippedLines {
	public:
		explicit clippedLines(const Strings& lines) : starts(lines.size(), 0), lines(lines) {
			std::vector<std::size_t> removed;
			std::size_t paired = 0;
			for(std::size_t index = HEADER_LINES; index < lines.size(); index++) {
				const char sign = lines[index][0];
				if(sign == '-') {
					removed.push_back(index);
				} else if(sign == '+' && paired < removed.size()) {
					startWhereDifferent(removed[paired++], index);
				} else if(sign != '+' && sign != NO_NEWLINE_SIGN) {
					removed.clear();
					paired = 0;
				}
			}
		}

		std::string at(std::size_t index) const {
			const std::string& line = lines[index];
			if(starts[index] == 0) return utf8Text::clipped(line, CLIP);
			return line.substr(0, 1) + "…" + utf8Text::clipped(std::string_view(line).substr(starts[index]), CLIP);
		}

	private:
		// Before "\ No newline at end of file", which may stand between a removed line and an added one.
		static constexpr char NO_NEWLINE_SIGN = '\\';
		// Where each line is shown from.
		std::vector<std::size_t> starts;
		const Strings& lines;

		void startWhereDifferent(std::size_t removed, std::size_t added) {
			const std::string& before = lines[removed];
			const std::string& after = lines[added];
			const auto found = std::mismatch(before.begin() + 1, before.end(), after.begin() + 1, after.end());
			const std::size_t offset = static_cast<std::size_t>(found.first - before.begin());
			if(offset < utf8Text::charStart(before, CLIP)) return;
			starts[removed] = utf8Text::charStart(before, offset - SHOWN_BEFORE);
			starts[added] = starts[removed];
		}
	};

	void emitLines(const Strings& lines, long long limit) {
		const clippedLines shown(lines);
		const long long count = static_cast<long long>(lines.size());
		for(long long index = 0; index < std::min(limit, count); index++) {
			const std::size_t place = static_cast<std::size_t>(index);
			ftReport::row(shown.at(place) + "\n", lines[place] + "\n");
		}
		if(count > limit) ftReport::note(std::to_string(count - limit) + " more diff lines; raise limit to see them");
	}

	// A text diff the changed leaves stand for is not shown; a pipe step still reads its lines.
	void leaveOut(const Strings& lines) {
		for(const std::string& line : lines) ftReport::row("", line + "\n");
		ftReport::note("the text diff is left out, as it is mostly formatting; limit="
			+ std::to_string(fileComparison::DEFAULT_LIMIT)
			+ " shows it");
	}

	bool readsIndentation(const diffSide& left, const diffSide& right) {
		return regex::matches(INDENTED_NAME, left.label()) || regex::matches(INDENTED_NAME, right.label());
	}

	// Shown: the counts, any byte cause, the diff clipped. Data: the diff's lines.
	void emitDiff(const std::string& names, const diffSide& left, const diffSide& right, const byteCauses& causes,
		const fileComparison::view& view) {
		Strings options;
		if(causes.endingsDiffer()) options.push_back("--strip-trailing-cr");
		const fileComparison::textDiff diff = fileComparison::unified({left.label(), left.path()},
			{right.label(), right.path()}, options);
		if(diff.hunks == 0) {
			ftReport::verdict(names + " differ only in bytes diff ignores: " + text::join("; ", causes.all()));
			return;
		}
		const std::string places = quantity::of(diff.hunks, "place", "places")
			+ " (+" + std::to_string(diff.changed.added) + " −" + std::to_string(diff.changed.removed) + " lines)";
		const std::optional<structuredDiff> data = structuredDiff::of(left, right);
		if(data) {
			data->report(left, right, places);
		} else {
			ftReport::verdict(names + " differ in " + places);
		}
		for(const std::string& cause : causes.all()) ftReport::note("also: " + cause);
		if(data && !view.isAsked && data->standsFor(diff.changed.added + diff.changed.removed)) {
			leaveOut(diff.lines);
			return;
		}
		if(data) ftReport::label("text diff:\n");
		if(causes.endingsDiffer()) ftReport::note("the diff ignores the line endings");
		emitLines(diff.lines, view.limit);
	}

	void count(char sign, fileComparison::lineCounts& counts) {
		if(sign == '+') counts.added++;
		if(sign == '-') counts.removed++;
	}

	// Counts the lines of a unified diff as it comes, piece by piece.
	class changeCount {
	public:
		void add(std::string_view piece) {
			while(!piece.empty()) {
				if(startsLine && line >= HEADER_LINES) count(piece[0], counts);
				const std::size_t newline = piece.find('\n');
				startsLine = newline != text::npos;
				if(!startsLine) return;
				line++;
				piece.remove_prefix(newline + 1);
			}
		}

		const fileComparison::lineCounts& found() const { return counts; }

	private:
		fileComparison::lineCounts counts;
		// The number of the line the next piece goes on with, from 0, and whether it is at the start of it.
		std::size_t line = 0;
		bool startsLine = true;
	};
}

int fileComparison::emit(const diffSide& left, const diffSide& right, const view& view) {
	const std::string names = left.label() + " and " + right.label();
	const std::string& leftBytes = left.content();
	const std::string& rightBytes = right.content();
	const long long leftSize = static_cast<long long>(leftBytes.size());
	if(leftBytes == rightBytes) {
		return ftReport::noResult(names + " are identical (" + byteSize::exactWithin(leftSize) + ")");
	}
	if(decodedFile::looksBinary(leftBytes) || decodedFile::looksBinary(rightBytes)) {
		ftReport::verdict(names + " are binary and differ: " + byteSize::exact(leftSize) + " vs "
			+ byteSize::exact(static_cast<long long>(rightBytes.size())) + ", first at byte "
			+ firstDifferingByte(leftBytes, rightBytes));
		noteArchives(left.label(), right.label());
		return FT_OK;
	}
	const byteCauses causes(left.label(), leftBytes, right.label(), rightBytes);
	if(!causes.sameText() || (causes.indentationDiffers() && readsIndentation(left, right))) {
		emitDiff(names, left, right, causes, view);
		return FT_OK;
	}
	ftReport::verdict(names + " have the same text, but the bytes differ");
	for(const std::string& cause : causes.all()) ftReport::row("  " + cause + "\n", cause + "\n");
	return FT_OK;
}

fileComparison::textDiff fileComparison::unified(const diffTarget& left, const diffTarget& right,
		const Strings& options) {
	Strings given = {"-u"};
	given.insert(given.end(), options.begin(), options.end());
	const diffProgram::answer made = diffProgram::compare(left, right, given);
	if(!made.problem.empty()) fail(made.problem);
	textDiff diff;
	if(made.output.empty()) return diff;
	diff.lines = textLines::of(made.output);
	const std::size_t lineCount = diff.lines.size();
	for(std::size_t index = HEADER_LINES; index < lineCount; index++) {
		const std::string& line = diff.lines[index];
		if(text::startsWith(line, "@@")) diff.hunks++;
		count(line[0], diff.changed);
	}
	return diff;
}

fileComparison::lineCounts fileComparison::changedLines(const std::string& left, const std::string& right) {
	changeCount changes;
	const diffProgram::answer made = diffProgram::compare({"left", left}, {"right", right}, {"-u"},
		[&changes](std::string_view piece) { changes.add(piece); });
	if(!made.problem.empty()) fail(made.problem);
	return changes.found();
}
