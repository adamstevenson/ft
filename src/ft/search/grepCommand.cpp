#include "argParser.h"
#include "carriageReturns.h"
#include "columnMatches.h"
#include "commands.h"
#include "crontabText.h"
#include "declaredMatches.h"
#include "doubledBackslashes.h"
#include "escapedCharacters.h"
#include "fail.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "inputSample.h"
#include "lineFilter.h"
#include "lineScan.h"
#include "matchedTimes.h"
#include "matchesElsewhere.h"
#include "nameForms.h"
#include "patternLimit.h"
#include "patternLiteral.h"
#include "patternSearch.h"
#include "process.h"
#include "regex.h"
#include "regexTools.h"
#include "rotatedSiblings.h"
#include "searchTargets.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wholeWord.h"
#include "widerMatches.h"
#include "wording.h"

#include <algorithm>
#include <unordered_set>

namespace {
	constexpr long long DEFAULT_LIMIT = 100;
	// The verdict splits matches by file for at most this many files.
	constexpr std::size_t PER_FILE_SHOWN = 10;
	// Bytes kept either side of a match. On by default because the alternative is a hit in a minified bundle printing
	// the whole 500KB line as "the match"; 200 clears any ordinary source line, which therefore prints whole and keeps
	// its anchor tag.
	constexpr long long DEFAULT_CLIP = 200;
	constexpr long long MOST_CONTEXT = 1000000000;
	// parseDuration, \bparseDuration\b, parseDuration\(, parseDuration\s*\(
	const std::string ONE_NAME = "~^(?:\\\\b)?[A-Za-z_]\\w{2,}(?:\\\\b)?(?:(?:\\\\s[*])?\\\\[(])?$~";
	const std::string BASIC_REGEX = "~\\\\(\\||\\{\\d)~";
	const std::string ESCAPED_CHARACTER = "~\\\\([.\\[\\](){}*+?|^$])~";
	// A line break as a pattern writes it. A set of characters, any other escape and a break that may be left out are
	// passed over whole.
	const std::string LINE_BREAK = R"re(~(?:\[\^?\]?(?:\\.|[^\]\\])*\]|(?:\\(?:n|x0[aA]|x\{0*[aA]\})|\n)(?=[?*{]))re"
		R"re(|\\(?!n|x0[aA]|x\{0*[aA]\}).)(*SKIP)(*FAIL)|\\(?:n|x0[aA]|x\{0*[aA]\})|\n~s)re";

	class grepCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// The patterns of a call as the caller wrote them: one per stdin line with --queries, else the first argument,
	// which is taken off the paths.
	Strings patternsGiven(const flagValues& flags, Strings& positional) {
		if(!flags.has("--queries")) {
			if(positional.size() < 2) fail("usage: ft grep [flags] <pattern> <file-or-dir...>");
			const std::string pattern = positional[0];
			positional.erase(positional.begin());
			return {pattern};
		}
		Strings patterns;
		std::unordered_set<std::string> known;
		for(std::string& pattern : text::split("\n", console::input())) {
			if(pattern.ends_with('\r')) pattern.pop_back();
			if(!pattern.empty() && known.insert(pattern).second) patterns.push_back(pattern);
		}
		if(patterns.empty()) fail("--queries expects one pattern per stdin line");
		if(positional.empty()) fail("usage: ft grep --queries <file-or-dir...>  (patterns on stdin)");
		return patterns;
	}

	// Why a pattern that found nothing may have been meant otherwise, or ''. A pattern written for grep's basic regex
	// (\| for alternation, \{2,3\} for a count) finds nothing here, because PCRE reads those escapes as literal
	// characters. \( and \+ are left alone: in PCRE they are the right way to match a literal paren or plus. A fixed
	// (-F) search reads its text as written, so a regex escape in it looks for a backslash the file does not have.
	std::string missExplained(const std::string& bare, bool isFixed) {
		if(!isFixed) {
			if(!regex::matches(BASIC_REGEX, bare)) return "";
			return "ft grep is PCRE, where \\| \\( \\) \\+ \\? \\{ \\} in " + bare + " are"
				" literal characters; write a|b for alternation and (a|b) for a group";
		}
		if(!regex::matches(ESCAPED_CHARACTER, bare)) return "";
		return "fixed (-F) reads the literal text " + bare + " as written, backslashes included; to find "
			+ regex::replace(ESCAPED_CHARACTER, "$1", bare) + ", drop the backslash";
	}

	// The pattern as the PCRE to run, before word=true is put to it.
	std::string writtenSource(const std::string& bare, const flagValues& flags) {
		if(flags.has("-F")) return regex::quoted(bare);
		return bare;
	}

	// Literal text quoted, and with word=true held to whole words, as grep -w matches only where no word character
	// touches the match on either side.
	std::string sourceOf(const std::string& bare, const flagValues& flags) {
		if(!flags.has("-w")) return writtenSource(bare, flags);
		return wholeWord::pattern(writtenSource(bare, flags));
	}

	std::string needleOf(const std::string& bare, const flagValues& flags, const std::string& modifiers) {
		return patternLiteral::required(regexTools::delimit(writtenSource(bare, flags), modifiers));
	}

	// Whether each match of the pattern, as writtenSource() gives it, holds a line break. One inside a group is not told.
	// Each break is read as more of them than the pattern has other characters, so they are the longest literal in it.
	bool needsLineBreak(const std::string& source) {
		if(!regex::matches(LINE_BREAK, source)) return false;
		const std::string breaks = text::repeat("\n", static_cast<long long>(source.size()) + 1);
		const std::string marked = regex::replace(LINE_BREAK, breaks, source);
		return text::contains(patternLiteral::required("~" + marked + "~"), "\n");
	}

	// Each pattern's literals are watched on their own.
	nearMisses nearMissesOf(const std::string& bare, const flagValues& flags, const std::string& modifiers) {
		if(flags.has("-F")) return {};
		return nearMisses(bare, modifiers);
	}

	// One with no pattern, which lets every file through, for a search that does not go line by line, that counts the
	// lines without a match, or whose pattern is bad, which the search itself tells.
	fileSieve sieveFor(const Strings& bares, const flagValues& flags, const std::string& modifiers) {
		if(flags.has("-v") || flags.has("--block") || flags.has("--multiline")) return {};
		fileSieve sieve;
		for(const std::string& bare : bares) {
			const std::string source = sourceOf(bare, flags);
			if(!regexTools::problem(source, modifiers).empty()) return {};
			const nearMisses misses = nearMissesOf(bare, flags, modifiers);
			const std::string needle = misses.sharedNeedle(needleOf(bare, flags, modifiers));
			sieve.add(regexTools::delimit(source, modifiers), needle, misses);
		}
		return sieve;
	}

	// Multiline and block show whole matches and blocks from the first on, so what counts or picks single lines, or
	// starts at a later one, would do nothing there.
	void refuseLineFlags(const flagValues& flags) {
		std::string mode = "multiline";
		if(flags.has("--block")) mode = "block";
		if(!flags.has("--" + mode)) return;
		const orderedMap<std::string, std::string> lineFlags = {{"-v", "invert"}, {"-c", "count"}, {"-l", "files_only"},
			{"-o", "only_matching"}, {"--offset", "offset"}, {"-C", "context"}};
		for(const auto& [flag, name] : lineFlags) {
			const bool isNumber = flag == "--offset" || flag == "-C";
			if(!flags.has(flag) || (isNumber && flags.integer(flag) <= 0)) continue;
			fail(name + " is for a search line by line, so it does not go with " + mode);
		}
	}

	// "3 patterns: " before the counts of a matches=[...] search, '' for one pattern.
	std::string patternsCounted(const Strings& bares) {
		if(bares.size() == 1) return "";
		return std::to_string(bares.size()) + " patterns: ";
	}

	// The ft_cron note when a file that matched is a crontab: the first of them, among the first few.
	void writeCrontabNote(const Strings& matchedFiles) {
		const std::size_t lookedAt = std::min(matchedFiles.size(), PER_FILE_SHOWN);
		for(std::size_t index = 0; index < lookedAt; index++) {
			if(!crontabText::holds(matchedFiles[index])) continue;
			crontabText::writeNote(matchedFiles[index]);
			return;
		}
	}

	// One call's search with its patterns read one way; a call whose patterns arrived with doubled backslashes may
	// make a second.
	class grepSearch {
	public:
		grepSearch(const Strings& bares, const flagValues& flags, const std::string& modifiers, searchTargets& targets)
			: bares(bares), flags(flags), modifiers(modifiers), targets(targets), filter(flags, modifiers),
			page(std::max(0LL, flags.integer("--offset")), limit()) {
			for(const std::string& bare : bares) {
				sources.push_back(sourceOf(bare, flags));
				patterns.push_back(regexTools::delimit(sources.back(), modifiers));
			}
		}

		// The exit code, once the answer is given.
		int answer() {
			if(flags.has("--block")) return withNotes(answerWithBlocks());
			if(flags.has("--multiline")) return withNotes(answerOverLines());
			readShape();
			const std::size_t patternCount = bares.size();
			for(std::size_t index = 0; index < patternCount; index++) searchFor(index);
			if(seeksCarriageReturn) noteCarriageReturns();
			const std::string lineBreaks = lineBreakWords();
			if(!shape.isInverted && !lineBreaks.empty()) misses.push_back(lineBreaks);
			if(total == 0) return answerNothing();
			printRows();
			return answerMatches();
		}

	private:
		// What one pattern found, and the rows it has on the page.
		struct patternRows {
			long long found;
			std::vector<matchPage::row> rows;
		};

		const Strings& bares;
		const flagValues& flags;
		const std::string& modifiers;
		searchTargets& targets;
		lineFilter filter;
		matchPage page;
		matchShape shape;
		// Each pattern as the PCRE to run, and that delimited.
		Strings sources;
		Strings patterns;
		// Beside each pattern.
		std::vector<patternRows> rowsFound;
		orderedMap<std::string, long long> fileCounts;
		long long total = 0;
		std::size_t patternsFound = 0;
		// Counted for an inverted search.
		long long linesRead = 0;
		// Of those, the ones its filter keeps or gave up on.
		long long linesPassing = 0;
		// The lines PCRE gave up on.
		long long uncheckedLines = 0;
		// The files whose rows are not marked when their line stands there more than once.
		Strings untaggedFiles;
		// Why patterns may have been meant otherwise.
		Strings misses;
		// Whether a pattern that looks for a \r matched no line.
		bool seeksCarriageReturn = false;
		// "; 76 more lines hold ..." for each pattern whose near misses matter.
		std::string nearMissWords;
		// "; 1 of 4 matches is inside a longer word ..."
		std::string insideWords;
		// "; by level: 12 ERROR, 2 INFO"
		std::string levelWords;
		// "; the match landed in bytes on 70 lines and status on 14 lines ..." for each pattern that mixes fields.
		std::string fieldWords;
		// The matching lines in the project outside the folders searched, when they are to be shown.
		Strings outsideLines;

		bool isFixed() const { return flags.has("-F"); }
		long long limit() const { return std::max(1LL, flags.integer("--limit", DEFAULT_LIMIT)); }
		long long clip() const { return std::max(0LL, flags.integer("--clip", DEFAULT_CLIP)); }

		void readShape() {
			shape.isInverted = flags.has("-v");
			shape.namesFiles = flags.has("-l");
			shape.countsLines = flags.has("-c") || shape.namesFiles;
			if(!shape.countsLines) shape.context = std::clamp(flags.integer("-C"), 0LL, MOST_CONTEXT);
			shape.showsMatchOnly = flags.has("-o") && shape.context == 0;
			if(flags.has("-o") && shape.context > 0) {
				ftReport::reading("only_matching was not used: with context the whole lines are shown");
			}
			if(shape.showsMatchOnly && !shape.countsLines) page.countEachMatch();
			shape.clip = clip();
			const bool isPlainListing = !shape.countsLines && shape.context == 0;
			shape.tagsRepeats = !shape.countsLines && !shape.showsMatchOnly && !flags.has("--no-tag")
				&& !toolMentions::isHidden("batch");
			shape.talliesGroups = isPlainListing && !shape.isInverted && bares.size() == 1 && regex::groupCount(patterns[0]) > 0;
		}

		void searchFor(std::size_t index) {
			const std::string& bare = bares[index];
			std::string needle;
			if(!shape.isInverted) needle = needleOf(bare, flags, modifiers);
			patternSearch search(patterns[index], needle, {shape, filter, targets}, page);
			if(!shape.isInverted) search.watch(nearMissesOf(bare, flags, modifiers), wordToWatch(bare));
			long long found = 0;
			const std::size_t fileCount = targets.paths().size();
			for(std::size_t file = 0; file < fileCount; file++) {
				if(!targets.mayHold(file, index)) continue;
				const std::string& path = targets.paths()[file];
				const long long inFile = search.searchFile(path);
				if(inFile > 0) fileCounts[path] += inFile;
				found += inFile;
			}
			total += found;
			if(found > 0) patternsFound++;
			linesRead += search.linesRead();
			linesPassing += search.linesPassing();
			uncheckedLines += search.uncheckedLines();
			const bool isUnmatched = found == 0 || (shape.isInverted && found == search.linesRead());
			if(isUnmatched && carriageReturns::areSoughtBy(sources[index], modifiers)) seeksCarriageReturn = true;
			for(const std::string& path : search.untaggedFiles()) {
				if(!text::isOneOf(path, untaggedFiles)) untaggedFiles.push_back(path);
			}
			if(search.captured().isTelling()) {
				ftReport::label(search.captured().text() + "\n");
				if(!flags.has("--limit")) page.cutTo(capturedTally::PAGE);
			}
			rowsFound.push_back({found, page.takeRows(0)});
			const std::string explained = missExplained(bare, isFixed());
			if(found == 0 && !explained.empty()) misses.push_back(explained);
			if(isFixed() && !shape.isInverted) {
				const std::string named = escapedCharacters::words(bare, modifiers, targets, filter);
				if(!named.empty()) misses.push_back(named);
			}
			insideWords = clause(search.insideWords().words(search.insideWords().exampleKey(), "word=true"));
			if(bares.size() == 1 && !shape.isInverted) levelWords = clause(search.levelsMatched().words());
			nearMissWords += clauseFor(bare, search.missesSeen().words(found));
			fieldWords += clauseFor(bare, search.fieldsMatched().words());
		}

		// The rows of each pattern under its name. Where the page leaves matches out, the name has their count, so that a
		// pattern whose matches lie past the page does not pass for one that has none.
		void printRows() {
			Strings unmatched;
			const std::size_t patternCount = bares.size();
			for(std::size_t index = 0; index < patternCount; index++) {
				patternRows& each = rowsFound[index];
				if(page.leavesOut() && each.found == 0) {
					unmatched.push_back(bares[index]);
					continue;
				}
				std::string counted;
				if(page.leavesOut()) counted = " (" + linesCounted(each.found) + ")";
				if(patternCount > 1) ftReport::label("# " + bares[index] + counted + "\n");
				matchPage::print(each.rows);
				each.rows = {};
			}
			if(unmatched.empty()) return;
			std::string none = "no match for ";
			if(shape.isInverted) none = "no line without a match for ";
			ftReport::label(none + briefList::of(unmatched) + "\n");
		}

		// Why patterns that go on over a line end find nothing line by line, '' when there is none.
		std::string lineBreakWords() const {
			Strings broken;
			for(const std::string& bare : bares) {
				if(needsLineBreak(writtenSource(bare, flags))) broken.push_back(bare);
			}
			if(broken.empty()) return "";
			std::string never = "it never matches";
			if(bares.size() > 1) never = briefList::of(broken) + " never matches";
			if(broken.size() > 1) never = briefList::of(broken) + " never match";
			return "lines are searched one by one, so " + never + "; multiline=true matches over lines";
		}

		void noteCarriageReturns() {
			const std::string words = carriageReturns::words(targets);
			if(!words.empty()) misses.push_back(words);
		}

		// The clause, with the pattern it is about when there are several.
		std::string clauseFor(const std::string& bare, const std::string& words) const {
			if(words.empty() || bares.size() == 1) return clause(words);
			return clause(bare + ": " + words);
		}

		// A match inside a longer word is read for one pattern only.
		embeddedMatches wordToWatch(const std::string& bare) const {
			if(bares.size() > 1 || flags.has("-w")) return embeddedMatches("", modifiers, isFixed());
			return embeddedMatches(bare, modifiers, isFixed());
		}

		static std::string clause(const std::string& words) {
			if(words.empty()) return "";
			return "; " + words;
		}

		// "40 files", or the name of the only one.
		std::string searchedWords() const {
			const Strings& paths = targets.paths();
			if(paths.size() == 1) return shownPath::of(paths[0]);
			return quantity::of(paths.size(), "file", "files");
		}

		// "every line of a.txt matches x". A file without lines is told apart, so that it does not pass for a sound one, and
		// so is a filter that keeps none of them.
		std::string allMatchedWords() const {
			const std::string searched = searchedWords();
			if(linesRead > 0 && linesPassing == 0 && filter.filters()) {
				return "no line of " + searched + " passes" + filter.words();
			}
			if(linesRead > 0) {
				return "every line of " + searched + filter.words() + " matches " + text::join(" and ", bares)
					+ patternLimit::clause(uncheckedLines, "line", "lines");
			}
			std::string isEmpty = " is empty, so it has";
			if(targets.paths().size() > 1) isEmpty = " are empty, so they have";
			return searched + isEmpty + " no line without a match for " + text::join(" or ", bares);
		}

		// "no match for FAIL in 40 files (where /api/)", with why a pattern that looks right may have missed.
		int answerNothing() {
			if(shape.isInverted) {
				return ftReport::noResult(allMatchedWords() + targets.decodedWords() + targets.clauses());
			}
			const std::string searched = searchedWords();
			// The look around the search counts for the exclude entries that targets.clauses() names as unmatched.
			const std::string elsewhere = elsewhereWords();
			const std::string sentence = "no match for " + text::join(" or ", bares) + " in " + searched + filter.words()
				+ patternLimit::clause(uncheckedLines, "line", "lines") + clause(text::join("; ", misses))
				+ targets.decodedWords() + targets.clauses() + nearMissWords + elsewhere
				+ clause(text::join("; ", formsNotes()));
			return inputSample::noResultInFile(sentence, targets.paths()[0]);
		}

		// The lines the pattern just missed and the matches outside go on the verdict line itself: as trailing notes,
		// runs read past them ("76 more lines hold took but not the whole pattern, e.g. took 0.47s" after a max).
		int answerMatches() {
			const Strings matchedFiles = fileCounts.keys();
			std::string counted = matchesCounted() + filter.words();
			if(!shape.countsLines) counted += perFileWords();
			if(patternsFound > 1) counted += ", each pattern counted by itself";
			counted += fieldWords + levelWords + nearMissWords + insideWords;
			if(!shape.isInverted) counted += columnMatches::verdictWords(matchedFiles, lineMatcher(patterns), filter, bares);
			if(!shape.isInverted && !shape.countsLines) {
				counted += matchedTimes::verdictWords(matchedFiles, patterns, filter);
			}
			counted += elsewhereWords();
			ftReport::verdict(patternsCounted(bares) + counted + targets.decodedWords()
				+ page.shownWords() + targets.unmatchedWords());
			printOutsideLines();
			if(uncheckedLines > 0) ftReport::note(patternLimit::words(uncheckedLines, "line", "lines"));
			if(!untaggedFiles.empty()) ftReport::note(patternSearch::untaggedWords(untaggedFiles));
			targets.writeNotes();
			for(const std::string& miss : misses) ftReport::note(miss);
			writeGroupsNote();
			page.writeCapNote();
			writeFormsNotes();
			const std::string spans = spansNote();
			if(!spans.empty()) ftReport::note(spans);
			writeCrontabNote(matchedFiles);
			return FT_OK;
		}

		void writeGroupsNote() const {
			if(!shape.showsMatchOnly || shape.isInverted || shape.countsLines) return;
			for(const std::string& pattern : patterns) {
				const int groups = regex::groupCount(pattern);
				if(groups < 2) continue;
				ftReport::note("only_matching kept group 1 alone of the pattern's " + std::to_string(groups)
					+ "; with (?:...) for each group the whole match is kept");
				return;
			}
		}

		std::string linesCounted(long long count) const {
			if(shape.isInverted) return quantity::of(count, "line without a match", "lines without a match");
			return quantity::of(count, "matching line", "matching lines");
		}

		// "12 matching lines in 3 of 40 files", "3 of 40 files match" for -l and -c, "in src/a.php" for one file.
		std::string matchesCounted() const {
			const std::string lines = linesCounted(total);
			const long long searched = static_cast<long long>(targets.paths().size());
			const std::string matched = std::to_string(fileCounts.size());
			if(shape.countsLines) return matched + " of " + quantity::of(searched, "file", "files") + " match, " + lines;
			if(searched == 1) return lines + " in " + shownPath::of(targets.paths()[0]);
			return lines + " in " + matched + " of " + std::to_string(searched) + " files";
		}

		// " (a.log 150, b.log 120, c.log 125)" when matches fall in several files, so the split is never worked
		// out from a capped page; the commonest PER_FILE_SHOWN files when more match.
		std::string perFileWords() const {
			if(fileCounts.size() < 2) return "";
			orderedMap<std::string, long long> commonest = fileCounts;
			commonest.sort([](const auto& left, const auto& right) { return left.second > right.second; });
			Strings parts;
			for(const auto& [path, count] : commonest) {
				if(parts.size() == PER_FILE_SHOWN) break;
				parts.push_back(shownPath::of(path) + " " + std::to_string(count));
			}
			if(fileCounts.size() > PER_FILE_SHOWN) parts.push_back(std::to_string(fileCounts.size() - PER_FILE_SHOWN) + " more");
			return " (" + text::join(", ", parts) + ")";
		}

		// The matches the search did not count: in older rotations of a named log, in the project around the folders
		// searched, and in the walked files the include globs turned away. None for an inverted search, whose matches
		// are the lines that do not hold the pattern.
		std::string elsewhereWords() {
			if(shape.isInverted) return "";
			const lineMatcher matcher(patterns);
			const lineQuery query{matcher, filter};
			std::string words;
			if(!targets.namedFiles().empty()) {
				Strings searched = targets.skippedFiles();
				searched.insert(searched.end(), targets.paths().begin(), targets.paths().end());
				const Strings logs = rotatedSiblings::searchWordsFor(targets.namedFiles(), searched,
					"ft_grep", query, total);
				for(const std::string& log : logs) words += clause(log);
			}
			if(!targets.area().isEmpty()) {
				matchesOutside outside(targets.area(), query, targets.includes().globs(), targets.excludes());
				words += clause(outside.words(total));
				if(isSearchForOneName()) outsideLines = outside.lines();
			}
			return words + clause(matchesLeftOut::words(targets.leftOut(), query, targets.includes(), total));
		}

		// A search for one name asks where it is used, and a use outside the folders searched counts as much as one in
		// them. Haiku 4.5 read "web/app (5)" on the verdict and still gave the calls in web/src for all there are.
		bool isSearchForOneName() const {
			if(shape.countsLines || shape.showsMatchOnly || bares.size() > 1) return false;
			return regex::matches(ONE_NAME, bares[0]);
		}

		// No data rows, so a pipe takes the lines searched for alone.
		void printOutsideLines() const {
			if(outsideLines.empty()) return;
			ftReport::label("these match too, outside the folders searched:\n");
			for(const std::string& line : outsideLines) ftReport::label(line + "\n");
		}

		void writeFormsNotes() const {
			for(const std::string& forms : formsNotes()) ftReport::note(forms);
		}

		Strings formsNotes() const {
			if(shape.isInverted) return {};
			return nameForms::notes(bares, patterns, targets.paths());
		}

		// Only for one pattern in one file: the search of a tree is for where a name is, not for how long it is.
		std::string spansNote() const {
			if(shape.isInverted || shape.countsLines || patterns.size() > 1 || targets.paths().size() > 1) return "";
			return declaredMatches::note(targets.paths()[0], patterns[0], total);
		}

		// A match that runs over lines is found here, so only what else the name goes by is left to say.
		int answerOverLines() {
			const int exit = spanningMatches(targets, limit(), clip()).report(bares, sources, modifiers);
			if(exit != FT_OK) return exit;
			for(const std::string& names : nameForms::namings(bares, patterns, targets.paths())) ftReport::note(names);
			return exit;
		}

		// How many blocks the matches fell in.
		int answerWithBlocks() {
			const lineFilter blockFilter(flags, modifiers + "m");
			enclosingBlocks blocks(targets, limit(), clip(), blockFilter);
			blocks.print(patterns);
			const long long turnedAway = blocks.droppedCount() + blocks.uncheckedBlocks();
			if(blocks.count() == 0 && turnedAway > 0) {
				return ftReport::noResult("none of the " + quantity::of(turnedAway, "block", "blocks")
					+ " around the matches of " + text::join(" or ", bares) + " in " + searchedWords() + " is kept"
					+ blockFilter.words() + patternLimit::clause(blocks.uncheckedLines(), "line", "lines")
					+ patternLimit::clause(blocks.uncheckedBlocks(), "block", "blocks")
					+ targets.decodedWords() + targets.clauses());
			}
			if(blocks.count() == 0) {
				return inputSample::noResultInFile("no match for " + text::join(" or ", bares)
					+ patternLimit::clause(blocks.uncheckedLines(), "line", "lines") + clause(lineBreakWords())
					+ targets.decodedWords() + targets.clauses(), targets.paths()[0]);
			}
			blocks.writeVerdict(patternsCounted(bares));
			blocks.writeNotes();
			ftReport::note(lineBreakWords());
			writeFormsNotes();
			return FT_OK;
		}

		// The notes follow a verdict; a noResult takes none.
		int withNotes(int exit) const {
			if(exit == FT_OK) targets.writeNotes();
			return exit;
		}
	};
}

commands::Made commands::grep() {
	return std::make_unique<grepCommand>();
}

std::string grepCommand::name() const {
	return "grep";
}

std::string grepCommand::summary() const {
	return "search files (PCRE) printing file:line:content";
}

std::string grepCommand::helpText() const {
	return std::string("usage: ft grep [-i] [-F] [-w] [-c] [-v] [-o] [-l] [-C <n>] "
		"[--clip <n>] [--multiline] [-r] [--include <glob>] [--exclude <glob>]\n"
		"               ") + lineFilter::USAGE + " <pattern> <file-glob-or-dir...>\n"
		"       ft grep --queries [flags] <file-glob-or-dir...>   (one pattern per stdin line)\n\n"
		"Prints file:line:content for each matching line, or line:content when one file is searched.\n"
		"--where keeps only the lines that also match it, --where-not drops those that do, as ft tally's do.\n"
		"With --block they judge each whole block: --block --where-not flush 'Close\\(' finds the Close without a flush.\n\n"
		"Most flags are grep's: -r walks folders, -v prints the lines that do not match, -c counts, -l names the\n"
		"files, -o prints the match alone, -w takes whole words, -C 3 adds context. rg -g '*.php' is\n"
		"--include '*.php', and grep -Pzo is --multiline. A glob such as 'tests/*.php' in quotes is expanded by ft.\n\n"
		+ argParser::optionsHelp(spec());
}

// The shape every command's spec() follows. 'cli' says how a parameter reaches the CLI: a flag ('-i', '--include'),
// 'positional' (in the order listed), 'stdin' (the payload; 'flag' names the switch that asks for it), 'command' (a
// boolean that selects another ft command), or 'mcp' (a tool-only parameter the translator handles itself). 'hidden':
// accepted, never documented; 'mcp' false: CLI only; 'when': only with that other parameter set (and not part of this
// command's own CLI).
Json grepCommand::spec() const {
	return Json::object({
		{"tool", "grep"},
		{"input", "files"},
		{"data", "line text; with count: count; with files_only: path"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"alpha", "{dir}/notes.txt", "{dir}/other.txt"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"zzz", "{dir}/notes.txt"})}, {"expect", "noResult"}}),
		})},
		{"synonyms", Json::object({{"name", "include"}})},
		{"coveredParams", Json::object({{"all", sharedParams::alwaysOn(
			"dropped all=true: ft_grep always searches hidden files and vendor folders")},
			{"line_numbers", sharedParams::alwaysOn(
				"dropped line_numbers=true: ft_grep always prints line numbers")}})},
		{"description", "Search files (grep -rn, rg). matches=[...] runs several PCREs in ONE call"
			+ toolMentions::advice(": find every edit site before ONE ft_batch") + ". Prints [path:]line:text"
			+ toolMentions::advice("; an untagged line is unique, an anchor; one repeated is tagged [Nx pin @L] "
				"(ft_batch hint=L); a [clipped] one is not") + "."
			+ toolMentions::advice(" Command output: ft_pipe.")},
		{"params", Json::object({
			{"pattern", Json::object({{"type", "string"}, {"cli", "positional"}, {"joins", "matches"},
				{"description", "One PCRE, written as-is: \\s, \\("}})},
			{"matches", Json::object({{"type", "array"}, {"cli", "stdin"}, {"flag", "--queries"},
				{"description", "Several PCREs (backslashes doubled)"}})},
			{"files", sharedParams::param("files", Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
			{"ignore_case", Json::object({{"type", "boolean"}, {"cli", "-i"}, {"terse", true}, {"description", "Ignore case"}})},
			{"fixed", Json::object({{"type", "boolean"}, {"cli", "-F"}, {"description", "Literal pattern"}})},
			{"word", Json::object({{"type", "boolean"}, {"cli", "-w"}, {"terse", true},
				{"description", "Whole words only (grep -w)"}})},
			{"multiline", Json::object({{"type", "boolean"}, {"cli", "--multiline"},
				{"description", "May span lines (\\n)"}})},
			{"count", Json::object({{"type", "boolean"}, {"cli", "-c"}, {"terse", true},
				{"description", "Matching lines per file (grep -c)"}})},
			{"invert", Json::object({{"type", "boolean"}, {"cli", "-v"}, {"terse", true},
				{"description", "Lines that do NOT match (grep -v)"}})},
			{"where", lineFilter::param("where")},
			{"where_not", lineFilter::param("where_not")},
			{"only_matching", Json::object({{"type", "boolean"}, {"cli", "-o"},
				{"description", "The match or its first group (grep -o)"}})},
			{"files_only", Json::object({{"type", "boolean"}, {"cli", "-l"}, {"terse", true},
				{"description", "Only names of files with a match (grep -l)"}})},
			{"recursive", Json::object({{"type", "boolean"}, {"cli", "-r"}, {"aliases", Json::list({"--recursive"})},
				{"description", "Walk folders (not .git, links, binaries)"}})},
			{"include", Json::object({{"type", "string"}, {"cli", "--include"}, {"placeholder", "glob"},
				{"description", "Names matching globs (a,b)"}})},
			{"exclude", sharedParams::param("exclude", Json::object({{"cli", "--exclude"}, {"placeholder", "glob"}}))},
			{"plain", Json::object({{"type", "boolean"}, {"cli", "--no-tag"},
				{"mcp", !toolMentions::isHidden("batch")}, {"description", "No [pin] tags"}})},
			{"context", Json::object({{"type", "integer"}, {"cli", "-C"}, {"placeholder", "n"}, {"terse", true},
				{"description", "N lines of context (grep -C)"}})},
			{"block", Json::object({{"type", "boolean"}, {"cli", "--block"},
				{"description", "Its enclosing block; where_not: those without it"}})},
			{"clip", Json::object({{"type", "integer"}, {"cli", "--clip"}, {"placeholder", "n"},
				{"description", "Bytes around a match (200; 0: whole lines)"}})},
			{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"},
				{"description", "Most matches (" + std::to_string(DEFAULT_LIMIT) + ")"}})},
			{"offset", Json::object({{"type", "integer"}, {"cli", "--offset"}, {"placeholder", "n"}, {"terse", true},
				{"description", "Skip the first N matches"}})},
			{"line_numbers", Json::object({{"type", "boolean"}, {"cli", "-n"}, {"hidden", true},
				{"description", "Accepted and ignored: line numbers are always printed"}})},
			{"tag", Json::object({{"type", "boolean"}, {"cli", "--tag"}, {"hidden", true},
				{"description", "Accepted and ignored: the tag is on by default"}})},
		})},
		{"requiredOneOf", Json::list({"pattern", "matches"})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int grepCommand::run(const Strings& arguments) {
	const parsedArguments call = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = call.flags;
	Strings positional = call.positional;
	std::string modifiers;
	if(flags.has("-i")) modifiers = "i";
	Strings bares = patternsGiven(flags, positional);
	if(!flags.has("-F")) bares = doubledBackslashes::compiling(bares, modifiers);
	searchTargets targets(flags);
	for(const std::string& path : positional) targets.add(path);
	const lineFilter filter(flags, modifiers);
	if(filter.filters() && flags.has("--multiline")) {
		fail("where and where_not keep or drop lines, or blocks with block=true, so they do not go with multiline");
	}
	if(filter.readsLogFields() && flags.has("--block")) {
		fail("log fields such as status>=500 are read from a line, so they do not go with block; give a PCRE");
	}
	refuseLineFlags(flags);
	targets.check(sieveFor(bares, flags, modifiers));
	if(targets.paths().empty()) {
		return ftReport::noResult("no file to search: " + text::join(" ", positional)
			+ " held none that passes include, exclude and the binary check" + targets.clauses());
	}
	ftReport::hold();
	const auto searched = [&](const Strings& patterns, const flagValues& filters) {
		return grepSearch(patterns, filters, modifiers, targets).answer();
	};
	// Not for invert, whose empty answer means every line matched, nor for a fixed pattern, which is literal.
	std::optional<Strings> readAgain;
	if(!flags.has("-F")) readAgain = doubledBackslashes::retryPatterns(bares, modifiers);
	const std::optional<flagValues> filtersAgain = doubledBackslashes::retryFlags(flags, modifiers);
	if(flags.has("-v") || (!readAgain && !filtersAgain)) return searched(bares, flags);
	Strings given = bares;
	const Strings filters = doubledBackslashes::patternsOf(flags);
	given.insert(given.end(), filters.begin(), filters.end());
	return doubledBackslashes::answeredOrRetried([&]() { return searched(bares, flags); },
		[&]() {
			targets.forgetSieve();
			return searched(readAgain.value_or(bares), filtersAgain.value_or(flags));
		}, given);
}
