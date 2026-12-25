#include "changeReporter.h"

#include "diffPrinter.h"
#include "ftReport.h"
#include "legacyCharset.h"
#include "streamWriter.h"
#include "text.h"

namespace {
	constexpr std::size_t SAMPLE_LIMIT = 20;
	constexpr long long FULL_DIFF_BYTES = 16777216;
	// A small file can still give a huge diff when nearly every line changes, and a full diff is held in memory.
	constexpr long long FULL_DIFF_CHANGES = 500;

	void labelLines(const std::string& mark, const std::string& text) {
		ftReport::label(mark + text::replace("\n", "\n" + mark, text) + "\n");
	}
}

void changeReporter::recordChange(long long lineNumber, std::string_view oldText,
	std::string_view newText, long long count) {
	changeTotal += count;
	if(wantsSamples()) samples.push_back({lineNumber, std::string(oldText), std::string(newText)});
}

bool changeReporter::wantsSamples() const {
	return isShown && samples.size() < SAMPLE_LIMIT;
}

void changeReporter::compare(const std::string& path, long long originalSize, streamWriter& writer) {
	if(!isShown) return;
	charset = legacyCharset::ofFile(path);
	if(originalSize > FULL_DIFF_BYTES || changeTotal > FULL_DIFF_CHANGES) return;
	diff = diffPrinter::diff(path, path, writer.settle());
	// The lines above the first hunk hold the path, which is not in the charset of the file.
	const std::size_t firstHunk = diff->find("\n@@ ");
	if(firstHunk != text::npos) diff->replace(firstHunk, text::npos, asUtf8(diff->substr(firstHunk)));
}

void changeReporter::show() const {
	if(!isShown) return;
	if(diff) {
		ftReport::label(*diff);
		return;
	}
	for(const sample& change : samples) {
		ftReport::label("@ line " + std::to_string(change.line) + "\n");
		labelLines("-", asUtf8(change.oldText));
		labelLines("+", asUtf8(change.newText));
	}
	const long long hidden = changeTotal - static_cast<long long>(samples.size());
	if(hidden > 0) ftReport::note(std::to_string(hidden) + " more change(s) not shown");
}

std::string changeReporter::asUtf8(const std::string& bytes) const {
	if(charset.empty()) return bytes;
	return legacyCharset::toUtf8(bytes, charset);
}
