#pragma once
#include "byteStream.h"
#include "caseMisses.h"
#include "countedFiles.h"
#include "decodedStream.h"
#include "embeddedMatches.h"
#include "fileStretch.h"
#include "lineFilter.h"
#include "literalMisses.h"
#include "text.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The non-blank lines of a text given directly (if one is) and of every file, for the commands that count them. The
// lines pass by one at a time and are not kept, so a log of any size takes the same memory; a second look reads them
// again.
class lineSource {
public:
	// A compressed or UTF-16/32 file counts as the text it holds; readNotes() names each.
	lineSource(const countedFiles& given, const std::optional<std::string>& input);
	// For the spec of a tool that reads its files so: recursive=true asks for nothing more.
	static Json coveredParams(const std::string& tool);

	// Counts every line. A counter has add(line, index), the line without its ending and a view that holds during the
	// call, and join(later, linesBefore). The lines of a large file are counted by several threads, a stretch at a time,
	// each into a counter fresh() makes, where index tells a line among those of the stretch; the counters are joined in
	// the order of the lines, with how many lines came before.
	template<typename Counter, typename Maker> void count(Counter& whole, const Maker& fresh);
	Strings files() const;

	// "; 76 more lines hold "took " but not the whole pattern, e.g. pay.log:2 ..." for a count's verdict, placed by
	// file and line; '' when no such line matters after this many matching lines. On the verdict, not in a note: a
	// max or total read first and a trailing note read past is how a run answered 1980ms over 2.5s.
	std::string nearMissVerdictWords(const literalMisses& literal, long long matched) const;
	// "; 1 of 4 matches is inside a longer word (req-7f3a91b, ...)" for a count's verdict, placed by file and line; ''
	// when it does not matter. On the verdict for the reason nearMissVerdictWords gives.
	std::string embeddedVerdictWords(const embeddedMatches& embedded) const;
	// The literal words as a clause of a count that found nothing.
	std::string nearMissClause(const literalMisses& literal) const;
	// "; logs/ also holds app.log.2.gz ...": the older rotations of the logs read that were left out and that hold
	// lines the patterns match and the filter keeps; tool names the count.
	std::string rotationClauses(const std::string& tool, const Strings& patterns, const lineFilter& filter) const;

	// The notes a command gives after its verdict: the files that were decoded, and those a glob passed over by case.
	Strings readNotes() const;
	// The noResult of a count that found nothing, with the first lines of the first input that has any under it, to
	// fit the pattern to.
	int nothingFound(const std::string& sentence) const;

private:
	struct input {
		// The name it is shown by.
		std::string source;
		// '' for the text given directly.
		std::string path;
		// The index of its first line, known once the lines have been read.
		long long firstIndex = 0;
	};
	using visitor = std::function<void(std::string_view line)>;

	std::vector<input> inputs;
	std::string inputText;
	// "a.log.1.gz: gzip-compressed, read decompressed" for each file that is not read as its bytes.
	Strings decoded;
	caseMisses globCaseMisses;

	std::unique_ptr<byteStream> streamOf(const input& input) const;
	static void eachLineOf(std::string_view text, const visitor& visit);
	void eachLineOf(const input& input, const visitor& visit) const;
	// "logs/a.log:12": where the line of this index is, the blank lines counted; its file is read again for it. '' for
	// an index that is ''.
	std::string origin(const std::string& index) const;
};

template<typename Counter, typename Maker> void lineSource::count(Counter& whole, const Maker& fresh) {
	struct stretchCount {
		Counter counter;
		long long lineCount = 0;
	};
	long long lineCount = 0;
	for(input& input : inputs) {
		input.firstIndex = lineCount;
		const long long size = decodedStream::sizeInStretches(input.path);
		if(size == 0) {
			eachLineOf(input, [&](std::string_view line) { whole.add(line, lineCount++); });
			continue;
		}
		std::vector<std::unique_ptr<stretchCount>> counts(fileStretch::countIn(size));
		fileStretch::each(input.path, size, [&](std::size_t stretch, const std::string& text) {
			auto counted = std::make_unique<stretchCount>(stretchCount{fresh()});
			eachLineOf(text, [&](std::string_view line) { counted->counter.add(line, counted->lineCount++); });
			counts[stretch] = std::move(counted);
		}, [&](std::size_t stretch) {
			whole.join(counts[stretch]->counter, lineCount);
			lineCount += counts[stretch]->lineCount;
			counts[stretch].reset();
		});
	}
}
