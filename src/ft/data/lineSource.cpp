#include "lineSource.h"

#include "decodedFile.h"
#include "ftReport.h"
#include "inputSample.h"
#include "lineScan.h"
#include "pathGlob.h"
#include "rotatedSiblings.h"
#include "shownPath.h"

namespace {
	std::string_view withoutEnding(std::string_view line) {
		if(line.ends_with("\r\n")) return line.substr(0, line.size() - 2);
		if(line.ends_with('\n')) return line.substr(0, line.size() - 1);
		return line;
	}
}

lineSource::lineSource(const countedFiles& given, const std::optional<std::string>& input)
	: globCaseMisses(given.misses()) {
	if(input) {
		inputText = *input;
		inputs.push_back({"stdin", ""});
	}
	for(const std::string& path : given.paths()) {
		const std::string shown = shownPath::of(path);
		const std::string howRead = decodedFile::howRead(path);
		if(!howRead.empty()) decoded.push_back(shown + ": " + howRead);
		inputs.push_back({shown, path});
	}
}

Json lineSource::coveredParams(const std::string& tool) {
	return Json::object({{"recursive", Json::object({{"values", Json::list({true, "true", 1, "1"})},
		{"note", "dropped recursive=true: " + tool + " always reads a folder with every folder below it"}})}});
}

std::unique_ptr<byteStream> lineSource::streamOf(const input& input) const {
	if(input.path.empty()) return byteStream::ofText(inputText);
	return decodedStream::open(input.path);
}

void lineSource::eachLineOf(std::string_view text, const visitor& visit) {
	while(!text.empty()) {
		const std::size_t length = std::min(text.find('\n'), text.size() - 1) + 1;
		const std::string_view line = withoutEnding(text.substr(0, length));
		if(!text::trimmed(line).empty()) visit(line);
		text.remove_prefix(length);
	}
}

void lineSource::eachLineOf(const input& input, const visitor& visit) const {
	const std::unique_ptr<byteStream> stream = streamOf(input);
	std::string_view line;
	while(stream->nextLine(line)) {
		line = withoutEnding(line);
		if(!text::trimmed(line).empty()) visit(line);
	}
	decodedStream::requireWhole(*stream, input.path);
}

Strings lineSource::files() const {
	Strings read;
	for(const input& input : inputs) {
		if(!input.path.empty()) read.push_back(input.path);
	}
	return read;
}

std::string lineSource::origin(const std::string& index) const {
	if(index.empty()) return "";
	const long long wanted = text::toInteger(index);
	const input* found = &inputs.front();
	for(const input& input : inputs) {
		if(input.firstIndex <= wanted) found = &input;
	}
	const std::unique_ptr<byteStream> stream = streamOf(*found);
	long long left = wanted - found->firstIndex;
	long long number = 0;
	std::string_view line;
	while(stream->nextLine(line)) {
		number++;
		if(text::trimmed(line).empty()) continue;
		if(left == 0) return found->source + ":" + std::to_string(number);
		left--;
	}
	return found->source;
}

std::string lineSource::nearMissVerdictWords(const literalMisses& literal, long long matched) const {
	if(!literal.matters(matched)) return "";
	return "; " + literal.words(matched, origin(literal.exampleKey()));
}

std::string lineSource::embeddedVerdictWords(const embeddedMatches& embedded) const {
	if(!embedded.matters()) return "";
	return "; " + embedded.words(origin(embedded.exampleKey()), embedded.wholeWordPattern());
}

std::string lineSource::nearMissClause(const literalMisses& literal) const {
	if(!literal.matters(0)) return "";
	return literal.clause(origin(literal.exampleKey()));
}

std::string lineSource::rotationClauses(const std::string& tool, const Strings& patterns,
	const lineFilter& filter) const {
	const Strings read = files();
	const lineMatcher matcher(patterns);
	std::string clauses;
	for(const std::string& words : rotatedSiblings::searchWordsFor(read, read, tool, {matcher, filter})) {
		clauses += "; " + words;
	}
	return clauses;
}

Strings lineSource::readNotes() const {
	Strings notes = decoded;
	const std::string caseWords = globCaseMisses.words(pathGlob::caseSelector(globCaseMisses));
	if(!caseWords.empty()) notes.push_back(caseWords);
	return notes;
}

int lineSource::nothingFound(const std::string& sentence) const {
	const std::string whole = sentence + globCaseMisses.clause(pathGlob::caseSelector(globCaseMisses));
	for(const input& input : inputs) {
		const Strings sample = inputSample::of(*streamOf(input));
		if(!sample.empty()) return inputSample::noResult(whole, input.source, sample);
	}
	return ftReport::noResult(whole);
}
