#include "outputFilter.h"

#include "byteStream.h"
#include "cappedRun.h"
#include "doubledBackslashes.h"
#include "files.h"
#include "ftSchema.h"
#include "givenValue.h"
#include "inputSample.h"
#include "pathMentions.h"
#include "patternLimit.h"
#include "regex.h"
#include "regexTools.h"
#include "replyBudget.h"
#include "showTool.h"
#include "wording.h"

#include <algorithm>

namespace {
	// The editors, whose result is a status line with nothing to sift.
	const Strings STATUS_TOOLS = {"ft_batch", "ft_write", "ft_replace", "ft_rm", "ft_mv", "ft_cp", "ft_mkdir",
		"ft_chmod", "ft_link"};
	// The parameters that pick files by name.
	const Strings SELECTORS = {"name", "iname", "regex", "include"};
	// A name's end: a dot, then an extension, an alternation or class of them, then $.
	const std::string NAME_END = R"re(~\\?\.(?:\(\?:|\()?[\w|\[\]]+\)?\$$~)re";
	// \.(jpg|png|mp4)$ or \.jpg$: one extension or a list of them, which globs can say.
	const std::string EXTENSIONS = R"re(~^\^?(?:\.\*)?\\\.(?:\(\?:|\()?([A-Za-z0-9]+(?:\|[A-Za-z0-9]+)*)\)?\$$~)re";
	// A path among a result line's words.
	const std::string PATH_WORD = R"re(~[^\s,():]*[./][^\s,():]*~)re";
	// What stands in the place of a read that failed.
	const std::string FAILED_READ = R"re(~^(?:files|reads)\[\d+\]: ~)re";
	constexpr std::size_t LINES_LOOKED_AT = 200;
	// How ft's notes begin that tell of rows past a limit.
	const std::string ROWS_LEFT_OUT = R"re(~^(?:\d+ more\b|capped at \d|stopped at limit \d)~)re";

	struct sifting {
		// The places of the lines kept.
		std::vector<std::size_t> kept;
		// How the pattern was read: " (read \\d as \d: ...)" when only its doubled backslashes read as one kept any,
		// '' otherwise.
		std::string readAs;
		// The pattern that kept them.
		std::string pattern;
		// The lines it took too many steps on to say whether they match.
		long long unchecked = 0;
	};

	sifting matching(const Strings& lines, const std::string& pattern) {
		const std::string delimited = regexTools::delimit(pattern);
		sifting sifting = {{}, "", pattern};
		for(std::size_t index = 0; index < lines.size(); index++) {
			if(regex::matches(delimited, lines[index])) sifting.kept.push_back(index);
			if(regex::lastFailed()) sifting.unchecked++;
		}
		return sifting;
	}

	sifting sifted(const Strings& lines, const std::string& pattern) {
		const sifting asGiven = matching(lines, pattern);
		if(!asGiven.kept.empty()) return asGiven;
		const std::optional<Strings> retried = doubledBackslashes::retryPatterns({pattern}, "");
		if(!retried) return asGiven;
		sifting readAgain = matching(lines, retried->front());
		readAgain.readAs = doubledBackslashes::matchedWords({pattern});
		if(readAgain.kept.empty()) readAgain.readAs = doubledBackslashes::missedWords({pattern});
		return readAgain;
	}

	Strings linesAt(const Strings& lines, const std::vector<std::size_t>& places) {
		Strings found;
		for(const std::size_t place : places) found.push_back(lines[place]);
		return found;
	}

	// The label and first lines of what a filter that kept nothing sifted, so the next call fits the pattern to them.
	// They are shown, never data.
	Strings sampleOf(const Strings& lines) {
		const std::unique_ptr<byteStream> source = byteStream::ofText(text::join("\n", textLines::filled(lines)));
		Strings sample = inputSample::of(*source);
		if(!sample.empty()) sample.insert(sample.begin(), inputSample::label("the result"));
		return sample;
	}

	bool isNote(const std::string& line) {
		return text::startsWith(line, ftResult::NOTE_PREFIX);
	}

	// "web/app.yaml" of "web/app.yaml: lines 1-16 of 16"; '' for a line that names no path before a colon.
	std::string headerLabel(const std::string& line) {
		if(isNote(line)) return "";
		const std::optional<regex::match> found = regex::first(R"re(~^([^\s:][^:\t]*?): ~)re", line);
		if(!found) return "";
		const std::string& label = (*found)[1];
		if(label.find_first_of("/.") == text::npos && !text::contains(line, ": lines ")) return "";
		return label;
	}

	// The path that heads the record each line belongs to, '' outside any. A record opens with a header line, first or
	// after a blank line, naming a path before its first ": "; a delimiter line, a note line or a failed read closes it.
	Strings recordLabels(const Strings& lines) {
		Strings labels;
		std::string label;
		bool opens = true;
		for(const std::string& line : lines) {
			const bool isDelimiter = line == showTool::READ_DELIMITER;
			const bool isFailure = opens && regex::matches(FAILED_READ, line);
			if(isDelimiter || isNote(line) || isFailure) label.clear();
			if(opens) {
				const std::string header = headerLabel(line);
				if(!header.empty()) label = header;
			}
			labels.push_back(label);
			opens = isDelimiter || text::trim(line).empty();
		}
		return labels;
	}

	// All that a result holds for a filter to sift: what a program wrote uncut, and no blocks folded.
	ftResult siftedWhole(const ftResult& given) {
		ftResult result = cappedRun::whole(given);
		if(!result.unfoldedBody.empty()) result.body = std::move(result.unfoldedBody);
		result.unfoldedBody.clear();
		return result;
	}

	// The kept lines of a result of several records (a block per file), each led by its record's path. The filter
	// drops each record's header, so without the path a kept line could only be tied to its file by its order. The lines
	// of any other result stay as they are.
	Strings labelled(const ftResult& result, const std::vector<std::size_t>& kept, const Strings& lines) {
		if(!result.hasSeveralSources) return linesAt(lines, kept);
		const Strings labels = recordLabels(lines);
		Strings records = givenValue::distinct(labels);
		std::erase(records, "");
		if(records.size() < 2) return linesAt(lines, kept);
		Strings shown;
		for(const std::size_t place : kept) {
			const std::string& label = labels[place];
			if(text::startsWith(lines[place], label)) {
				shown.push_back(lines[place]);
			} else {
				shown.push_back(label + ": " + lines[place]);
			}
		}
		return shown;
	}

	// The kept lines and the paths that head their records.
	Strings namingLines(const std::vector<std::size_t>& kept, const Strings& lines) {
		Strings naming = linesAt(recordLabels(lines), kept);
		givenValue::append(naming, linesAt(lines, kept));
		return naming;
	}

	// Takes out the files and folders that some line named and no kept line does. They are sought together, so that a
	// file is not found where a folder's longer name begins with its own.
	void keepNamed(ftResult& result, const std::string& base, const Strings& lines, const Strings& kept) {
		Strings paths = result.files.value_or(Strings());
		givenValue::append(paths, result.folders);
		if(paths.empty()) return;
		const pathMentions mentions(paths, base);
		const std::unordered_set<std::string> named = mentions.in(lines);
		const std::unordered_set<std::string> stillNamed = mentions.in(kept);
		const auto isDropped = [&](const std::string& path) { return named.contains(path) && !stillNamed.contains(path); };
		if(result.files) std::erase_if(*result.files, isDropped);
		std::erase_if(result.folders, isDropped);
	}

	// "filter kept 12 of 395 lines"
	std::string keptWords(const sifting& sifting, const Strings& lines) {
		return "filter kept " + std::to_string(sifting.kept.size()) + " of "
			+ quantity::of(lines.size(), "line", "lines") + sifting.readAs
			+ patternLimit::clause(sifting.unchecked, "line", "lines");
	}

	// Whether the pattern matches the base name of a path in the first lines of the result.
	bool matchesAName(const std::string& pattern, const Strings& lines) {
		const std::string delimited = regexTools::delimit(pattern);
		const std::size_t lookedAt = std::min(lines.size(), LINES_LOOKED_AT);
		for(std::size_t index = 0; index < lookedAt; index++) {
			for(const regex::match& word : regex::all(PATH_WORD, lines[index])) {
				if(regex::matches(delimited, files::nameOf(word[0]))) return true;
			}
		}
		return false;
	}

	// "*.jpg,*.png,*.mp4" for \.(jpg|png|mp4)$, '' for a pattern globs cannot say.
	std::string globsOf(const std::string& pattern) {
		const std::optional<regex::match> found = regex::first(EXTENSIONS, pattern);
		if(!found) return "";
		return "*." + text::replace("|", ",*.", (*found)[1]);
	}

	// The parameter that picks the files the pattern meant: iname for a list of extensions, which also takes .JPG;
	// else the tool's name regex; else its globs.
	std::string selectorWords(const std::string& pattern, const Json& parameters) {
		const std::string globs = globsOf(pattern);
		if(!globs.empty() && parameters.has("iname")) return "iname=\"" + globs + "\" picks files by name";
		if(parameters.has("regex")) return "regex=\"" + pattern + "\" picks files by name";
		if(!globs.empty() && parameters.has("include")) return "include=\"" + globs + "\" picks files by name";
		if(!globs.empty() && parameters.has("name")) return "name=\"" + globs + "\" picks files by name";
		if(parameters.has("iname")) return "name and iname globs pick files by name";
		if(parameters.has("include")) return "include globs pick files by name";
		return "name globs pick files by name";
	}

	// The note when the pattern looks written to pick files, or kept no line but matches a file name in them, for a
	// tool that picks files by name; '' otherwise. Measured: ft_hash compare=true with filter="\\.(jpg|png|mp4)$" kept
	// nothing, and its summary over every file was reported as the answer for the photos and videos.
	std::string fileFilterNote(const sifting& sifting, const Strings& lines, const Json& parameters) {
		const auto isParameter = [&](const std::string& selector) { return parameters.has(selector); };
		if(std::ranges::none_of(SELECTORS, isParameter)) return "";
		const std::string& pattern = sifting.pattern;
		if(!regex::matches(NAME_END, pattern) && (!sifting.kept.empty() || !matchesAName(pattern, lines))) return "";
		return "filter picks result lines, not files: the counts above cover every file; "
			+ selectorWords(pattern, parameters);
	}
}

bool outputFilter::appliesTo(const mcpTool& tool) {
	return !text::isOneOf(tool.name, STATUS_TOOLS) && !tool.takes(PARAMETER) && !tool.synonyms.has(PARAMETER);
}

Json outputFilter::servedSchema(const mcpTool& tool) {
	Json schema = tool.inputSchema;
	if(appliesTo(tool)) schema["properties"][PARAMETER] = sharedParams::property(PARAMETER);
	return schema;
}

bool outputFilter::isGiven(const Json& step, const mcpTool& tool) {
	return step.has(PARAMETER) && !tool.takes(PARAMETER);
}

std::string outputFilter::refusal(const Json& pattern) {
	if(!pattern.isText() || pattern.text().empty()) return "filter takes a PCRE, such as \"ERROR|WARN\"; nothing ran";
	const std::string problem = regexTools::problem(pattern.text());
	if(problem.empty()) return "";
	return "filter is not a PCRE that compiles (" + problem + "): " + pattern.text() + "; nothing ran";
}

std::string outputFilter::replyOf(const ftResult& result, const std::string& pattern, const Json& parameters) {
	ftResult whole = siftedWhole(result);
	Strings missing;
	for(const std::string& note : whole.notes) {
		if(tellsOfMissing(note)) missing.push_back(ftResult::NOTE_PREFIX + note);
	}
	std::erase_if(whole.notes, tellsOfMissing);
	Strings lines = text::split("\n", text::trimRight(whole.text(), "\n"));
	ftResult shown;
	shown.verdict = lines[0];
	lines.erase(lines.begin());
	const sifting sifting = sifted(lines, pattern);
	shown.body = text::join("\n", labelled(whole, sifting.kept, lines));
	Strings closing = {keptWords(sifting, lines)};
	if(sifting.kept.empty()) {
		closing[0] += "; the first line counts the whole result, before the filter";
		givenValue::append(closing, sampleOf(lines));
	}
	const std::string note = fileFilterNote(sifting, lines, parameters);
	if(!note.empty()) closing.push_back(ftResult::NOTE_PREFIX + note);
	givenValue::append(closing, missing);
	const std::string ending = "\n" + text::join("\n", closing);
	const std::size_t room = replyBudget::BYTES - std::min(replyBudget::BYTES, ending.size());
	return replyBudget::fitted(shown, room).text() + ending;
}

ftResult outputFilter::appliedToResult(const ftResult& given, const std::string& pattern, const std::string& base) {
	ftResult result = siftedWhole(given);
	// It would answer with the lines the filter drops.
	result.within = nullptr;
	const Strings lines = textLines::of(result.body);
	const sifting sifting = sifted(lines, pattern);
	Strings shown = labelled(result, sifting.kept, lines);
	if(shown.empty()) shown = sampleOf(lines);
	result.body = text::join("\n", shown);
	const Strings dataLines = textLines::of(result.data);
	const std::vector<std::size_t> dataKept = matching(dataLines, sifting.pattern).kept;
	result.data.clear();
	for(const std::size_t place : dataKept) result.data += dataLines[place] + "\n";
	result.notes.push_back(keptWords(sifting, lines));
	// A step that feeds another shows its errors beside what the filter kept, and only the end of long ones.
	if(!result.earlierErrors.empty()) {
		result.errors = "… " + std::to_string(result.earlierErrors.size()) + " earlier bytes of it were cut\n" + result.errors;
		result.earlierErrors.clear();
	}
	// Its text holds the sample's lines, out of which a next step would read files.
	if(sifting.kept.empty() && !result.files) result.files = Strings();
	Strings all = lines;
	givenValue::append(all, dataLines);
	Strings kept = namingLines(sifting.kept, lines);
	givenValue::append(kept, linesAt(dataLines, dataKept));
	keepNamed(result, base, all, kept);
	return result;
}

// A step or a file that a note is about stands before it, each ended by ": ".
bool outputFilter::tellsOfMissing(const std::string& note) {
	std::size_t start = 0;
	while(true) {
		const std::string words = note.substr(start);
		if(regex::matches(ROWS_LEFT_OUT, words) || replyBudget::isCutNote(words) || cappedRun::isLossNote(words)) return true;
		const std::size_t colon = words.find(": ");
		if(colon == text::npos) return false;
		start += colon + 2;
	}
}
