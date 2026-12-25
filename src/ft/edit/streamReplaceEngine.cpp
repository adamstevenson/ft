#include "streamReplaceEngine.h"

#include "changeReporter.h"
#include "editGuards.h"
#include "fail.h"
#include "fileProbe.h"
#include "files.h"
#include "ftReport.h"
#include "legacyCharset.h"
#include "lineEndings.h"
#include "shownPath.h"
#include "streamReader.h"
#include "streamWriter.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <deque>
#include <set>

namespace {
	constexpr std::size_t CHUNK_BYTES = 1024 * 1024;

	struct rewrittenFile {
		rewrittenFile(const fileProbe& probe, bool showsDiff)
			: probe(probe), writer(probe.path(), probe.terminator()), reporter(showsDiff) {}

		fileProbe probe;
		streamWriter writer;
		changeReporter reporter;
		long long count = 0;
		// '' unless what was looked for or written had to be put in it.
		std::string charset;
		// What replacing the file changed beside its content, once it is replaced.
		std::string replacing = "";
	};

	std::vector<textReplacer::found> matchesIn(std::string_view text, const textReplacer& replacer, bool firstOnly) {
		if(!firstOnly) return replacer.allIn(text);
		std::optional<textReplacer::found> first = replacer.firstIn(text);
		if(!first) return {};
		return {std::move(*first)};
	}

	// Replaces a text that holds no line break in the file's raw bytes, whatever its lines: a file that is one line
	// larger than memory is no different.
	class literalPass {
	public:
		literalPass(rewrittenFile& file, const textReplacer& replacer)
			: file(file), search(replacer.literalText()), replacement(replacer.replacementText()),
				crlfReplacement(lineEndings::withEnding(replacement, "\r\n")) {}

		void run() {
			const std::unique_ptr<byteStream> stream = byteStream::ofFile(file.probe.path());
			bool isLast = !stream;
			while(!isLast) {
				isLast = stream->read(CHUNK_BYTES, buffer) < CHUNK_BYTES;
				buffer.erase(0, replaceSettled(isLast));
			}
			if(!stream || !stream->isSound()) fail("cannot read: " + file.probe.path() + ": " + files::lastProblem());
			file.writer.finish(true);
		}

	private:
		rewrittenFile& file;
		std::string search;
		std::string replacement;
		// For a line that ends in \r\n.
		std::string crlfReplacement;
		std::string buffer;
		long long bufferLine = 1;
		// The ending of the line last replaced in, and where in the buffer that line ends.
		std::string_view ending;
		std::size_t endingKnownTo = 0;
		// How far into the buffer a line was already sampled.
		std::size_t sampledTo = 0;
		// The bytes before the first match.
		long long untouched = 0;

		// Nothing is written until a match is found, so a file without one is only read.
		void keep(std::string_view bytes) {
			if(file.count == 0) {
				untouched += static_cast<long long>(bytes.size());
			} else {
				file.writer.writeRaw(bytes);
			}
		}

		// Writes the buffer up to where no match can still be cut short by its end, and answers how far that is.
		std::size_t replaceSettled(bool isLast) {
			std::size_t settled = buffer.size();
			if(!isLast) settled = settledSize();
			std::size_t written = 0;
			sampledTo = 0;
			endingKnownTo = 0;
			std::size_t position = buffer.find(search);
			while(position < settled) {
				keep(std::string_view(buffer).substr(written, position - written));
				if(file.count == 0) file.writer.keepStart(untouched);
				file.writer.writeRaw(replacementAt(position));
				record(position);
				written = position + search.size();
				position = buffer.find(search, written);
			}
			settled = std::max(settled, written);
			keep(std::string_view(buffer).substr(written, settled - written));
			if(file.reporter.wantsSamples()) {
				bufferLine += textLines::breaksIn(std::string_view(buffer).substr(0, settled));
			}
			return settled;
		}

		// Whole lines, or, inside a line longer than the buffer, all but the bytes a match could start in.
		std::size_t settledSize() const {
			const std::size_t newline = buffer.rfind('\n');
			if(newline != text::npos) return newline + 1;
			return buffer.size() - std::min(buffer.size(), search.size() - 1);
		}

		const std::string& replacementAt(std::size_t position) {
			if(replacement == crlfReplacement) return replacement;
			if(position >= endingKnownTo) {
				ending = lineEndings::at(buffer, position, file.probe.terminator());
				endingKnownTo = std::min(buffer.find('\n', position), buffer.size());
			}
			if(ending == "\r\n") return crlfReplacement;
			return replacement;
		}

		void record(std::size_t position) {
			file.count++;
			if(position < sampledTo || !file.reporter.wantsSamples()) {
				file.reporter.recordUnsampledChange();
				return;
			}
			const std::string_view bytes = buffer;
			const std::size_t lineStart = bytes.rfind('\n', position) + 1;
			sampledTo = std::min(bytes.find('\n', position), bytes.size());
			const std::string line = text::trimRight(bytes.substr(lineStart, sampledTo - lineStart), "\r");
			file.reporter.recordChange(bufferLine + textLines::breaksIn(bytes.substr(0, lineStart)), line,
				text::trimRight(text::replace(search, replacement, line), "\r"));
		}
	};

	std::string withReplacements(std::string_view text, const std::vector<textReplacer::found>& matches) {
		std::string changed;
		std::size_t copied = 0;
		for(const textReplacer::found& match : matches) {
			changed += text.substr(copied, match.offset - copied);
			changed += match.replacement;
			copied = match.end();
		}
		changed += text.substr(copied);
		return changed;
	}

	void linePass(rewrittenFile& file, const textReplacer& replacer, bool firstOnly) {
		streamReader reader = streamReader::ofFile(file.probe.path());
		std::size_t untouched = 0;
		// Of the line, or for a last one without any, of the line before it.
		std::string ending = file.probe.terminator();
		while(const std::optional<streamReader::line> line = reader.nextLine()) {
			if(!line->terminator.empty()) ending = line->terminator;
			const std::vector<textReplacer::found> matches = matchesIn(line->content, replacer, firstOnly);
			if(matches.empty() && file.count == 0) {
				untouched += line->content.size() + line->terminator.size();
				continue;
			}
			if(matches.empty()) {
				file.writer.writeLine(line->content, line->terminator);
				continue;
			}
			if(file.count == 0) file.writer.keepStart(static_cast<long long>(untouched));
			const long long count = static_cast<long long>(matches.size());
			const std::string changed = withReplacements(line->content, matches);
			file.count += count;
			file.reporter.recordChange(reader.lineCount(), line->content, changed, count);
			file.writer.writeLine(lineEndings::withEnding(changed, ending), line->terminator);
			if(firstOnly) {
				reader.drainInto(file.writer);
				break;
			}
		}
		file.writer.finish(reader.hadTrailingTerminator());
	}

	// Slides a window of as many lines as a match can span down the file, a line at a time. The text searched starts
	// with the line that a match is to start in, so a pattern sees it whole however far the search in it has come. Once
	// the window reaches the end of the file, every match left lies in it, and one search finds them all.
	class windowPass {
	public:
		windowPass(rewrittenFile& file, const textReplacer& replacer)
			: file(file), replacer(replacer), reader(streamReader::ofFile(file.probe.path())),
				window(static_cast<long long>(replacer.windowLines())), endings(file.probe.terminator()) {}

		void run(bool firstOnly) {
			fill();
			while(start < buffer.size() && (!firstOnly || file.count == 0)) {
				search(firstOnly);
				fill();
			}
			keepUpTo(buffer.size());
			reader.drainInto(file.writer);
			file.writer.finish(true);
		}

	private:
		rewrittenFile& file;
		const textReplacer& replacer;
		streamReader reader;
		long long window;
		lineEndings endings;
		std::string buffer;
		// Where in the buffer the text searched starts, and which line of the file that is.
		std::size_t start = 0;
		long long startLine = 1;
		// How far the buffer is written, which is where the search goes on.
		std::size_t at = 0;
		// From the start of the text searched to the end of the buffer.
		long long newlines = 0;
		bool hasReachedEnd = false;

		void fill() {
			while(newlines < window && !hasReachedEnd) {
				const std::optional<streamReader::line> next = reader.nextLine();
				hasReachedEnd = !next || next->terminator.empty();
				if(!next) return;
				buffer += next->content;
				endings.add(next->terminator);
				if(hasReachedEnd) return;
				buffer += '\n';
				newlines++;
			}
		}

		// The last place in the text searched where a match may start: the end of its first line, or of its last one.
		std::size_t lastStart(std::string_view searched) const {
			if(!hasReachedEnd || replacer.seesTextStart()) return std::min(searched.find('\n'), searched.size());
			if(searched.ends_with('\n')) return searched.size() - 1;
			return searched.size();
		}

		// Replaces the matches that start by there. The next to be searched is then the line after it, or the rest of
		// the one a match ended in.
		void search(bool firstOnly) {
			const std::string_view searched = std::string_view(buffer).substr(start);
			const std::size_t last = start + lastStart(searched);
			replacer.eachFrom(searched, at - start, [this, last, firstOnly](const textReplacer::found& match) {
				if(start + match.matchStart() > last) return false;
				replace(match);
				return at <= last && !firstOnly;
			});
			if(at > last) {
				startAt(buffer.rfind('\n', at - 1) + 1);
			} else {
				keepUpTo(std::min(last + 1, buffer.size()));
				startAt(at);
			}
		}

		void replace(const textReplacer::found& match) {
			keepUpTo(start + match.offset);
			const std::string_view replaced = std::string_view(buffer).substr(at, match.length);
			file.writer.writeRaw(endings.inPlaceOf(replaced, match.replacement));
			record(replaced, match.replacement);
			file.count++;
			at += match.length;
		}

		void record(std::string_view replaced, const std::string& replacement) {
			if(!file.reporter.wantsSamples()) {
				file.reporter.recordUnsampledChange();
				return;
			}
			const std::string_view passed = std::string_view(buffer).substr(start, at - start);
			file.reporter.recordChange(startLine + textLines::breaksIn(passed), replaced, replacement);
		}

		void keepUpTo(std::size_t end) {
			file.writer.writeRaw(endings.restored(std::string_view(buffer).substr(at, end - at)));
			at = end;
		}

		// The lines before the next start are written. They are let go of once they are most of the buffer, as the rest
		// of it has to be moved each time.
		void startAt(std::size_t next) {
			const long long passed = textLines::breaksIn(std::string_view(buffer).substr(start, next - start));
			startLine += passed;
			newlines -= passed;
			start = next;
			if(start <= buffer.size() / 2) return;
			buffer.erase(0, start);
			at -= start;
			start = 0;
		}
	};

	// A pattern whose . takes newlines can match across the whole file, so all of it is held.
	void wholeFilePass(rewrittenFile& file, const textReplacer& replacer, bool firstOnly) {
		streamReader reader = streamReader::ofFile(file.probe.path());
		std::string content;
		lineEndings endings(file.probe.terminator());
		while(const std::optional<streamReader::line> line = reader.nextLine()) {
			content += line->content;
			endings.add(line->terminator);
			if(!line->terminator.empty()) content += '\n';
		}
		const std::vector<textReplacer::found> matches = matchesIn(content, replacer, firstOnly);
		if(matches.empty()) return;
		file.count = static_cast<long long>(matches.size());
		const std::string_view text = content;
		std::size_t written = 0;
		for(const textReplacer::found& match : matches) {
			file.writer.writeRaw(endings.restored(text.substr(written, match.offset - written)));
			file.writer.writeRaw(endings.inPlaceOf(text.substr(match.offset, match.length), match.replacement));
			written = match.end();
		}
		file.writer.writeRaw(endings.restored(text.substr(written)));
	}

	void rewrite(rewrittenFile& file, textReplacer& replacer, const flagValues& flags) {
		replacer.useFor(file.probe.path(), flags);
		const bool firstOnly = flags.has("--first");
		const std::string literal = replacer.literalText();
		const bool isPlainText = !literal.empty() && literal.find_first_of("\r\n") == text::npos;
		if(isPlainText && !firstOnly) {
			literalPass(file, replacer).run();
		} else if(replacer.windowLines() == 1) {
			linePass(file, replacer, firstOnly);
		} else if(replacer.windowLines() == textReplacer::WHOLE_FILE) {
			wholeFilePass(file, replacer, firstOnly);
		} else {
			windowPass(file, replacer).run(firstOnly);
		}
		if(file.count == 0) return;
		replacer.requireEncodable(file.probe.path());
		file.charset = replacer.charset();
	}

	// A file named twice, or by a link as well, is one file.
	Strings withoutRepeats(const Strings& paths) {
		std::set<std::string> seen;
		Strings distinct;
		for(const std::string& path : paths) {
			if(seen.insert(files::resolved(path).value_or(path)).second) distinct.push_back(path);
		}
		return distinct;
	}

	void requireCount(long long total, const Strings& paths, const flagValues& flags, const std::string& literal) {
		const long long expected = flags.integer("--expect", total);
		if(total == expected) return;
		fail("expected " + std::to_string(expected) + " replacement(s) but found " + std::to_string(total)
			+ " — nothing written" + editGuards::matchSites(paths, literal), FT_NO_MATCH);
	}

	void requireResultsParse(std::deque<rewrittenFile>& rewritten, const flagValues& flags) {
		for(rewrittenFile& file : rewritten) {
			if(file.count > 0) editGuards::requireResultParses(file.probe.path(), file.writer.settle(), flags);
		}
	}

	std::string missWords(const std::vector<fileProbe>& probes, const textReplacer& replacer, const std::string& literal) {
		const auto hasCrlf = [](const fileProbe& probe) { return probe.terminator() == "\r\n"; };
		if(replacer.seeksCarriageReturn() && std::ranges::any_of(probes, hasCrlf)) {
			return "\n  the file's lines end in \\r\\n, which ft keeps apart from the text, so a \\r there is never found; "
				"leave it out of the search" + toolMentions::advice(", or take every one out with ft_encoding to_lf=true");
		}
		Strings paths;
		for(const fileProbe& probe : probes) paths.push_back(probe.path());
		return editGuards::diagnoseMiss(paths, literal);
	}

	// Puts every new content in its place. A file that cannot be replaced ends that, and the error tells which are
	// written by then and which are not.
	void replaceFiles(std::deque<rewrittenFile>& rewritten) {
		std::string problem;
		Strings written;
		Strings left;
		for(rewrittenFile& file : rewritten) {
			if(file.count == 0) continue;
			if(!problem.empty()) {
				left.push_back(file.probe.path());
				continue;
			}
			const streamWriter::placing placed = file.writer.place();
			problem = placed.problem;
			if(!problem.empty()) continue;
			file.replacing = placed.note;
			written.push_back(file.probe.path());
			ftReport::file(file.probe.path());
		}
		if(problem.empty()) return;
		if(!written.empty()) problem += "\n  written before that: " + briefList::ofPaths(written);
		if(!left.empty()) problem += "\n  not written either: " + briefList::ofPaths(left);
		fail(problem);
	}

	void giveVerdict(const std::deque<rewrittenFile>& rewritten, long long total, bool isDry) {
		const auto changed = std::count_if(rewritten.begin(), rewritten.end(),
			[](const rewrittenFile& file) { return file.count > 0; });
		const std::string counted = std::to_string(total) + " replacement(s) in " + std::to_string(changed) + " file(s)";
		if(isDry) {
			ftReport::verdict("ft: dry run — " + counted + ", nothing written");
		} else {
			ftReport::verdict("ft: " + counted + ftReport::DONE);
		}
	}
}

void streamReplaceEngine::run(const Strings& given, const flagValues& flags, textReplacer& replacer) {
	const Strings paths = withoutRepeats(given);
	const std::vector<fileProbe> probes = fileProbe::probeAll(paths);
	for(const fileProbe& probe : probes) editGuards::requireWritable(probe.path());
	// As given: each file has it in its own charset.
	const std::string literal = replacer.literalText();
	std::deque<rewrittenFile> rewritten;
	const bool isDry = flags.has("--dry");
	const bool showsDiff = flags.has("--diff");
	long long total = 0;
	for(const fileProbe& probe : probes) {
		rewrittenFile& file = rewritten.emplace_back(probe, showsDiff);
		rewrite(file, replacer, flags);
		total += file.count;
		if(file.count == 0 || (isDry && !showsDiff)) {
			file.writer.discard();
		} else {
			file.writer.settle();
		}
	}
	requireCount(total, paths, flags, literal);
	if(total == 0) fail("no matches — nothing written" + missWords(probes, replacer, literal), FT_NO_MATCH);
	if(!isDry) requireResultsParse(rewritten, flags);
	for(rewrittenFile& file : rewritten) {
		if(file.count > 0) file.reporter.compare(file.probe.path(), file.probe.size(), file.writer);
	}
	if(!isDry) replaceFiles(rewritten);
	giveVerdict(rewritten, total, isDry);
	for(const rewrittenFile& file : rewritten) {
		if(file.count == 0) continue;
		const std::string& path = file.probe.path();
		const std::string name = shownPath::onOneLine(path);
		const std::string count = std::to_string(file.count);
		ftReport::row(name + ": " + count + " replacement(s)\n", name + "\t" + count + "\n");
		file.reporter.show();
		if(!file.charset.empty()) ftReport::note(path + ": " + legacyCharset::keptNote(file.charset));
		if(!file.replacing.empty()) ftReport::note(file.replacing);
	}
}
