#include "nameForms.h"

#include "blockResolver.h"
#include "encoding.h"
#include "files.h"
#include "parallelWork.h"
#include "patternLiteral.h"
#include "regex.h"
#include "regexTools.h"
#include "shownPath.h"
#include "smallText.h"
#include "wording.h"

#include <algorithm>
#include <cctype>

namespace {
	constexpr std::size_t MOST_FILES = 2000;
	constexpr std::size_t MOST_WORDS = 8;
	constexpr std::size_t LINES_JOINED = 4;
	// The opening characters compared to tell records apart: enough for a date or a time with its separators.
	constexpr std::size_t STAMP_LENGTH = 8;
	constexpr std::size_t SHOWN = 4;
	constexpr std::size_t QUOTED = 120;
	const std::string LETTER_ESCAPE = "~\\\\[A-Za-z]~";
	const std::string LITERAL_WORD = "~[A-Za-z_][A-Za-z0-9_]{2,}~";
	const std::string DECLARING = "class|interface|trait|enum|struct|union|type|typedef|record"
		"|protocol|module|namespace|def"
		"|function|func|fn|sub|proc|procedure|macro|table|view";
	// What stands before a value's name where it is set, beside the keywords above.
	const std::string SETTING = "const|constexpr|static|final|let|var|val|define";
	// Other words of code that stand before or after a name.
	const std::string RELATING = "import|export|use|from|select|implements|extends|new|return|public|private|protected"
		"|async|await|throws?|catch|instanceof|typeof";
	// The start of a line on which "X as Y" gives X another name, up to X. Elsewhere it is a cast to a type or prose, as
	// it is after the = of "export const count = input as number".
	const std::string NAMES_FOLLOW = "^\\s*(?:(?:pub|extern|import|export|use)\\b[^=]*?|(?:from|select|except"
		"|(?:(?:left|right|full|inner|cross|natural)\\s+(?:outer\\s+)?)?join|(?:async\\s+)?with)\\b.*?)";
	// What ends an "X as Y" that stands alone on a line of a list of names.
	const std::string ENDS_LISTED_NAME = "\\b(?=\\s*(?:[,;})]|from\\b|$))";
	const std::string SEVERAL_WORDS = "~^[\\w',.-]+(?: [\\w',.-]+)+$~";
	const std::string COMMENT_LINE = "~^\\s*(?://|/?\\*|#+(?:\\s|!|$)|--|<!--|;)~";

	// Whether a pattern is a phrase of prose or a message, whose last word is no name.
	bool isPhrase(const std::string& bare) {
		if(!regex::matches(SEVERAL_WORDS, bare)) return false;
		return !regex::matches("~\\b(?:" + DECLARING + "|" + SETTING + "|" + RELATING + ")\\b~i", bare);
	}

	// Whether a comment starts at this byte of a line of code; the slashes of http:// start none.
	bool opensComment(std::string_view line, std::size_t at) {
		const std::string_view mark = line.substr(at, 2);
		if(mark == "/*") return true;
		if(mark == "//") return at == 0 || line[at - 1] != ':';
		return mark == "# " && at > 0 && (line[at - 1] == ' ' || line[at - 1] == '\t');
	}

	// Whether what starts at this byte of the line is code: no part of a comment, nor of a text in quotes.
	bool isCode(std::string_view line, std::size_t at) {
		if(regex::matches(COMMENT_LINE, line)) return false;
		char quote = '\0';
		for(std::size_t index = 0; index < at; index++) {
			const char character = line[index];
			if(character == '\\') {
				index++;
			} else if(quote != '\0') {
				if(character == quote) quote = '\0';
			} else if(character == '"' || character == '\'' || character == '`') {
				quote = character;
			} else if(opensComment(line, index)) {
				return false;
			}
		}
		return quote == '\0';
	}

	// The pattern's last literal word of three or more characters, escapes such as \s and \w left out.
	std::string lastWord(const std::string& bare) {
		const std::vector<regex::match> words = regex::all(LITERAL_WORD, regex::replace(LETTER_ESCAPE, " ", bare));
		if(words.empty()) return "";
		return words.back()[0];
	}

	// A pattern cut in two after its last word, to try the second part on the line after one that the first part matches
	// to its end.
	class cutPattern {
	public:
		// bare is the pattern, delimited the one it is run as, with its modifiers.
		cutPattern(const std::string& bare, const std::string& word, const std::string& delimited) {
			const std::size_t cut = bare.rfind(word) + word.size();
			const std::string rest = bare.substr(cut);
			const std::string modifiers = delimited.substr(delimited.rfind(delimited[0]) + 1);
			const std::string untilWord = "(?:" + bare.substr(0, cut) + ")$";
			const std::string afterWord = "^(?:" + rest + ")";
			// Nothing more than the end of a line or a word is asked for.
			if(regex::matches("~^(?:\\\\b|[$)])*$~", rest)) return;
			// The word is in a group.
			if(!regexTools::problem(untilWord, modifiers).empty() || !regexTools::problem(afterWord, modifiers).empty()) return;
			before = regexTools::delimit(untilWord, modifiers);
			after = regexTools::delimit(afterWord, modifiers);
		}

		// The next line may open with a sign that belongs to the name there: \Countable, *next.
		bool isCarriedOver(std::string_view line, std::string_view next) const {
			if(before.empty() || !regex::matches(before, text::trimRight(line))) return false;
			const std::string whole = text::trim(next);
			const std::string named(text::trimLeft(whole, "\\'\"&*$"));
			for(const std::string& start : {" " + whole, whole, " " + named, named}) {
				if(regex::matches(after, start)) return true;
			}
			return false;
		}

	private:
		std::string before;
		std::string after;
	};

	// The first STAMP_LENGTH characters with every digit as 0 and every letter as a, '' when they hold no digit.
	std::string stampShape(std::string_view line) {
		std::string opening = text::part(text::trimLeft(line), 0, STAMP_LENGTH);
		const auto isDigit = [](unsigned char character) { return std::isdigit(character) != 0; };
		if(opening.size() < STAMP_LENGTH || std::none_of(opening.begin(), opening.end(), isDigit)) return "";
		for(char& character : opening) {
			if(isDigit(static_cast<unsigned char>(character))) character = '0';
			if(std::isalpha(static_cast<unsigned char>(character))) character = 'a';
		}
		return opening;
	}

	// Two lines that each open with a stamp of one shape, digits in it (a date, a time, a line number), are two
	// records of a log or a listing, never one statement wrapped: ERROR.*E_LOCK_TIMEOUT joined an ERROR record to a
	// later WARN one and named it a match over lines.
	bool areSeparateRecords(std::string_view first, std::string_view last) {
		const std::string firstStamp = stampShape(first);
		return !firstStamp.empty() && firstStamp == stampShape(last);
	}

	std::string clipped(const std::string& text) {
		if(encoding::length(text) <= QUOTED) return text;
		return "… " + encoding::lastCharacters(text, QUOTED);
	}

	// Where the forms of one word stand.
	struct formPlaces {
		Strings spans;
		Strings breaks;
		// The lines that give it another name: those of a file that uses it by that name, with where, and the others.
		Strings followedRenames;
		Strings renames;
		Strings namings;
		// What those lines give the name to, once each, and the lines that declare it.
		Strings originals;
		Strings originalLines;
		Strings declarations;
		// The files that declare the word, and those that match without declaring it.
		Strings declaringFiles;
		Strings matchingFiles;
		// The other matching lines of the files that declare it.
		Strings usesBesideDeclaration;

		void add(const formPlaces& later) {
			spans.insert(spans.end(), later.spans.begin(), later.spans.end());
			breaks.insert(breaks.end(), later.breaks.begin(), later.breaks.end());
			followedRenames.insert(followedRenames.end(), later.followedRenames.begin(), later.followedRenames.end());
			renames.insert(renames.end(), later.renames.begin(), later.renames.end());
			namings.insert(namings.end(), later.namings.begin(), later.namings.end());
			for(const std::string& original : later.originals) {
				// Of more than are shown none is followed.
				if(originals.size() > SHOWN) break;
				if(!text::isOneOf(original, originals)) originals.push_back(original);
			}
			declarations.insert(declarations.end(), later.declarations.begin(), later.declarations.end());
			declaringFiles.insert(declaringFiles.end(), later.declaringFiles.begin(), later.declaringFiles.end());
			matchingFiles.insert(matchingFiles.end(), later.matchingFiles.begin(), later.matchingFiles.end());
			usesBesideDeclaration.insert(usesBesideDeclaration.end(), later.usesBesideDeclaration.begin(),
				later.usesBesideDeclaration.end());
		}
	};

	// "limits.ts:2 \"export const RETRY_LIMIT = 6;\"" for each line of the file that declares the name or sets it.
	Strings linesDeclaring(const std::string& name, const std::string& path) {
		const std::optional<std::string> content = smallText::of(path);
		if(!content || !text::contains(*content, name)) return {};
		const std::string declaring = "~\\b(?:" + DECLARING + "|" + SETTING + ")\\s+(?:\\w+\\s+)?" + name
			+ "\\b|^\\s*" + name + "\\s*=(?!=)~";
		Strings found;
		const lineViews lines = blockResolver::linesOf(*content);
		const std::size_t lineCount = lines.size();
		for(std::size_t index = 0; index < lineCount; index++) {
			if(!regex::matches(declaring, lines[index])) continue;
			found.push_back(shownPath::of(path) + ":" + std::to_string(index + 1) + " \""
				+ utf8Text::clipped(text::trim(lines[index]), QUOTED) + "\"");
		}
		return found;
	}

	class soughtWord {
	public:
		// bare is the side of the pattern whose last word it is.
		soughtWord(const std::string& word, const std::string& bare, const std::string& pattern)
			: word(word), pattern(pattern), cut(bare, word, pattern), isName(!isPhrase(bare)),
			wordPattern("~\\b" + word + "\\b~"),
			renamingPattern("~(?|" + NAMES_FOLLOW + "\\b\\K" + asWritten(word) + "\\s+as\\s+([A-Za-z_]\\w*)"
				"|^\\s*\\K" + asWritten(word) + "\\s+as\\s+([A-Za-z_]\\w*)" + ENDS_LISTED_NAME + ")~i"),
			namingPattern("~(?:" + NAMES_FOLLOW + "|^\\s*)\\b\\K([A-Za-z_]\\w*)\\s+as\\s+" + asWritten(word)
				+ ENDS_LISTED_NAME + "~i"),
			declaringPattern("~\\b(?:" + DECLARING + ")\\s+" + asWritten(word) + "\\b~i") {}

		const std::string& name() const { return word; }

		// Called from several threads at once.
		formPlaces placesIn(const std::string& shown, const lineViews& lines) const {
			formPlaces forms;
			Strings uses;
			const std::size_t lineCount = lines.size();
			for(std::size_t index = 0; index < lineCount; index++) {
				const std::string_view line = lines[index];
				if(line.find(word) == text::npos || !regex::matches(wordPattern, line)) continue;
				const std::string at = shown + ":" + std::to_string(index + 1);
				const std::size_t declaredBefore = forms.declarations.size();
				if(isName) addNamings(forms, lines, index, at);
				if(regex::matches(pattern, line)) {
					const bool isUse = forms.declarations.size() == declaredBefore && !regex::matches(COMMENT_LINE, line);
					if(isUse) uses.push_back(at);
					continue;
				}
				const std::string span = spanEndingAt(lines, index);
				if(!span.empty()) {
					forms.spans.push_back(shown + ":" + span);
				} else if(endsWithWord(line) && index + 1 < lineCount && cut.isCarriedOver(line, lines[index + 1])) {
					forms.breaks.push_back(at + " \"" + clipped(text::trim(line)) + "\"");
				}
			}
			if(!forms.declarations.empty()) {
				forms.declaringFiles.push_back(shown);
				forms.usesBesideDeclaration = uses;
			} else if(!uses.empty()) {
				forms.matchingFiles.push_back(shown);
			}
			return forms;
		}

		// Where the word stands in a form the line search missed, '' for nowhere.
		std::string missedWords(const formPlaces& forms) const {
			Strings parts;
			if(!forms.spans.empty()) {
				parts.push_back(quantity::of(forms.spans.size(), "match runs", "matches run")
					+ " over several lines, which a line search does not see: " + briefList::of(forms.spans, SHOWN)
					+ "; multiline=true matches across lines");
			}
			if(!forms.breaks.empty()) {
				parts.push_back(quantity::of(forms.breaks.size(), "line ends", "lines end")
					+ " right after it, so what the pattern wants there is on the next line: "
					+ briefList::of(forms.breaks, SHOWN) + "; read on from there");
			}
			return text::join("; ", parts);
		}

		// What else the word is given to, and what declares it, '' for one thing by one name.
		std::string namingWords(const formPlaces& forms) const {
			Strings parts;
			if(!forms.namings.empty()) {
				parts.push_back(quantity::of(forms.namings.size(), "line gives", "lines give")
					+ " something else the name " + word + ": " + briefList::of(forms.namings, SHOWN)
					+ declaredWords(forms.originalLines)
					+ "; what is imported from there is that, not a " + word + " declared elsewhere");
			}
			if(forms.declarations.size() > 1) {
				parts.push_back(std::to_string(forms.declarations.size()) + " lines declare " + word + ": "
					+ briefList::of(forms.declarations, SHOWN) + "; check which one each match means"
					+ besideWords(forms));
				if(!forms.usesBesideDeclaration.empty()) {
					parts.back() += "; files that declare it use it too: " + briefList::of(forms.usesBesideDeclaration, SHOWN);
				}
			}
			return text::join("; ", parts);
		}

		// Said apart from the rest: in one long note the other name was read past.
		Strings renameNotes(const formPlaces& forms) const {
			Strings notes;
			if(!forms.followedRenames.empty()) notes.push_back(renamedWords(forms.followedRenames));
			if(!forms.renames.empty()) notes.push_back(renamedWords(forms.renames) + "; search for that name too");
			return notes;
		}

	private:
		std::string word;
		std::string pattern;
		cutPattern cut;
		bool isName;
		std::string wordPattern;
		// The forms most languages and query files share: "X as Y" gives X another name (PHP and Rust use, TypeScript
		// and Python import, SQL), on a line that opens as NAMES_FOLLOW says or alone on a line of a list, and a declaring
		// keyword before a name declares it.
		std::string renamingPattern;
		// "Y as X" the other way round.
		std::string namingPattern;
		std::string declaringPattern;

		// The word for a pattern that reads its keywords in any case: function user(): User declares no User.
		static std::string asWritten(const std::string& word) { return "(?-i:" + word + ")"; }

		// Where the line gives the word another name, gives something else the word for a name, or declares it.
		void addNamings(formPlaces& forms, const lineViews& lines, std::size_t index, const std::string& at) const {
			const std::string_view line = lines[index];
			const auto standsInCode = [&](const regex::match& found) {
				return isCode(line, static_cast<std::size_t>(found.offset()));
			};
			const std::optional<regex::match> renaming = regex::first(renamingPattern, line);
			if(renaming && standsInCode(*renaming)) {
				const std::string shown = at + " \"" + (*renaming)[0] + "\"";
				std::string used;
				// Each look for uses reads the whole file, so only the names that can be shown are looked for.
				if(forms.followedRenames.size() + forms.renames.size() < SHOWN) used = usesOf((*renaming)[1], lines, index);
				if(used.empty()) {
					forms.renames.push_back(shown);
				} else {
					forms.followedRenames.push_back(shown + ", used there at " + used);
				}
			}
			const std::optional<regex::match> naming = regex::first(namingPattern, line);
			if(naming && standsInCode(*naming)) {
				forms.namings.push_back(at + " \"" + (*naming)[1] + " as " + word + "\"");
				forms.originals.push_back((*naming)[1]);
			}
			const std::optional<regex::match> declaring = regex::first(declaringPattern, line);
			if(declaring && standsInCode(*declaring)) forms.declarations.push_back(at);
		}

		std::string renamedWords(const Strings& renames) const {
			return quantity::of(renames.size(), "line gives", "lines give") + " " + word
				+ " another name: " + briefList::of(renames, SHOWN);
		}

		// "line 6 "class LiveRates implements Contract"": where the file that renames the word uses the other name, only
		// the lines the pattern would match with that name when there are any; '' for nowhere.
		std::string usesOf(const std::string& otherName, const lineViews& lines, std::size_t renamedAt) const {
			const std::string named = "~\\b" + otherName + "\\b~";
			const std::string sought = text::replace(word, otherName, pattern);
			Strings matching;
			Strings holding;
			const std::size_t lineCount = lines.size();
			for(std::size_t index = 0; index < lineCount; index++) {
				if(index == renamedAt) continue;
				const std::optional<regex::match> use = regex::first(named, lines[index]);
				if(!use || !isCode(lines[index], static_cast<std::size_t>(use->offset()))) continue;
				holding.push_back("line " + std::to_string(index + 1) + " \""
					+ utf8Text::clipped(text::trim(lines[index]), QUOTED) + "\"");
				if(regex::matches(sought, lines[index])) matching.push_back(holding.back());
			}
			if(!matching.empty()) return briefList::of(matching, SHOWN);
			if(holding.empty()) return "";
			return briefList::of(holding, SHOWN);
		}

		bool endsWithWord(std::string_view line) const {
			const std::string shown = text::trimRight(line);
			return shown.ends_with(word) && isCode(shown, shown.size() - word.size());
		}

		// " (src/Geo/ZoneRates.php is in the folder of src/Geo/RateProvider.php)": a name with no path or import most often
		// means its neighbour. Haiku 4.5 took ZoneRates for a user of the other RateProvider. '' when all that declare it
		// share one folder.
		static std::string besideWords(const formPlaces& forms) {
			Strings folders;
			Strings beside;
			for(const std::string& declaring : forms.declaringFiles) {
				const std::string folder = files::folderOf(declaring);
				if(text::isOneOf(folder, folders)) continue;
				folders.push_back(folder);
				Strings neighbours;
				for(const std::string& matching : forms.matchingFiles) {
					if(files::folderOf(matching) == folder) neighbours.push_back(matching);
				}
				if(!neighbours.empty()) beside.push_back(briefList::of(neighbours, SHOWN) + " beside " + declaring);
			}
			if(folders.size() < 2 || beside.empty()) return "";
			return " (" + briefList::of(beside, SHOWN) + ")";
		}

		static std::string declaredWords(const Strings& originalLines) {
			if(originalLines.empty()) return "";
			return "; that is declared at " + briefList::of(originalLines, SHOWN);
		}

		// "4-6 \"final class EcbRates ... RateProvider\"" when, with up to LINES_JOINED lines joined, the pattern
		// matches across the break into this line; '' when it does not, or when an earlier line of the window already
		// matches on its own, since the search showed that one.
		std::string spanEndingAt(const lineViews& lines, std::size_t index) const {
			const std::string last = text::trim(lines[index]);
			std::string above;
			for(std::size_t back = 1; back < LINES_JOINED && back <= index; back++) {
				const std::string_view first = lines[index - back];
				if(regex::matches(pattern, first) || areSeparateRecords(first, lines[index])) return "";
				above = text::trim(first) + " " + above;
				const std::string joined = above + last;
				if(crosses(joined, above.size())) {
					return std::to_string(index - back + 1) + "-" + std::to_string(index + 1) + " \"" + clipped(joined) + "\"";
				}
			}
			return "";
		}

		bool crosses(const std::string& joined, std::size_t lastStart) const {
			const std::vector<regex::match> found = regex::all(pattern, joined);
			return std::any_of(found.begin(), found.end(), [&](const regex::match& match) {
				return static_cast<std::size_t>(match.offset()) < lastStart && match.end() > lastStart;
			});
		}
	};

	// The word each side of each pattern's | asks for, once each.
	std::vector<soughtWord> wordsIn(const Strings& bares, const Strings& patterns) {
		std::vector<soughtWord> sought;
		Strings taken;
		const std::size_t count = bares.size();
		for(std::size_t index = 0; index < count; index++) {
			for(const std::string& bare : patternLiteral::alternatives(bares[index])) {
				const std::string word = lastWord(bare);
				if(word.empty() || text::isOneOf(word, taken) || taken.size() == MOST_WORDS) continue;
				taken.push_back(word);
				sought.emplace_back(word, bare, patterns[index]);
			}
		}
		return sought;
	}

	// The forms of several words in the files searched, each file read once.
	class formsReader {
	public:
		explicit formsReader(const std::vector<soughtWord>& sought) : sought(sought), places(sought.size()) {}

		void readAll(const Strings& paths) {
			if(sought.empty()) return;
			const std::size_t pathCount = paths.size();
			std::size_t filesRead = 0;
			std::size_t from = 0;
			while(from < pathCount && filesRead < MOST_FILES) {
				const std::size_t count = std::min(MOST_FILES - filesRead, pathCount - from);
				std::vector<placesByWord> read(count);
				parallelWork::each(count, static_cast<long long>(count) * parallelWork::FILE_COST_BYTES, [&](std::size_t index) {
					read[index] = placesIn(paths[from + index]);
					return true;
				});
				for(const placesByWord& inFile : read) {
					if(!inFile.empty()) filesRead++;
					const std::size_t wordCount = inFile.size();
					for(std::size_t word = 0; word < wordCount; word++) places[word].add(inFile[word]);
				}
				from += count;
			}
			if(from < pathCount) {
				scope = "in the first " + std::to_string(from) + " of " + std::to_string(pathCount) + " files ";
			}
		}

		// Looks up what the lines found give the names to, one step on: Haiku 4.5 was told of `RETRY_LIMIT as
		// MAX_RETRIES` and still gave the value of the MAX_RETRIES it had on its screen.
		void followNamings(const Strings& paths) {
			const std::size_t count = std::min(MOST_FILES, paths.size());
			const long long cost = static_cast<long long>(count) * parallelWork::FILE_COST_BYTES;
			for(formPlaces& forms : places) {
				if(forms.originals.size() > SHOWN) continue;
				for(const std::string& original : forms.originals) {
					std::vector<Strings> found(count);
					parallelWork::each(count, cost, [&](std::size_t index) {
						found[index] = linesDeclaring(original, paths[index]);
						return true;
					});
					for(const Strings& lines : found) {
						forms.originalLines.insert(forms.originalLines.end(), lines.begin(), lines.end());
					}
				}
			}
		}

		void forgetMissedMatches() {
			for(formPlaces& forms : places) {
				forms.spans.clear();
				forms.breaks.clear();
			}
		}

		Strings notes() const {
			Strings notes;
			const std::size_t wordCount = sought.size();
			for(std::size_t index = 0; index < wordCount; index++) {
				const soughtWord& word = sought[index];
				Strings parts = {word.missedWords(places[index]), word.namingWords(places[index])};
				std::erase(parts, "");
				if(!parts.empty()) notes.push_back(word.name() + ": " + scope + text::join("; ", parts));
				for(const std::string& renamed : word.renameNotes(places[index])) notes.push_back(scope + renamed);
			}
			return notes;
		}

	private:
		using placesByWord = std::vector<formPlaces>;

		const std::vector<soughtWord>& sought;
		placesByWord places;
		// "in the first 2000 of 5000 files " when not all were looked at, else ''.
		std::string scope;

		// None at all for a file that smallText passes over.
		placesByWord placesIn(const std::string& path) const {
			const std::optional<std::string> content = smallText::of(path);
			if(!content) return {};
			placesByWord found(sought.size());
			std::optional<lineViews> lines;
			const std::size_t wordCount = sought.size();
			for(std::size_t word = 0; word < wordCount; word++) {
				if(!text::contains(*content, sought[word].name())) continue;
				if(!lines) lines = blockResolver::linesOf(*content);
				found[word] = sought[word].placesIn(shownPath::of(path), *lines);
			}
			return found;
		}
	};

	// The words must outlive the reader.
	formsReader formsIn(const Strings& paths, const std::vector<soughtWord>& sought) {
		formsReader reader(sought);
		reader.readAll(paths);
		reader.followNamings(paths);
		return reader;
	}
}

Strings nameForms::notes(const Strings& bares, const Strings& patterns, const Strings& paths) {
	const std::vector<soughtWord> sought = wordsIn(bares, patterns);
	return formsIn(paths, sought).notes();
}

Strings nameForms::namings(const Strings& bares, const Strings& patterns, const Strings& paths) {
	const std::vector<soughtWord> sought = wordsIn(bares, patterns);
	formsReader reader = formsIn(paths, sought);
	reader.forgetMissedMatches();
	return reader.notes();
}
