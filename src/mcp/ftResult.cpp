#include "ftResult.h"

#include "fail.h"
#include "givenValue.h"

namespace {
	std::string bodyIn(std::string output, const std::string& verdict, const Strings& notes) {
		if(!verdict.empty() && text::startsWith(output, verdict + "\n")) output.erase(0, verdict.size() + 1);
		std::string noteLines;
		for(const std::string& note : notes) noteLines += ftResult::NOTE_PREFIX + note + "\n";
		if(text::endsWith(output, noteLines)) output.resize(output.size() - noteLines.size());
		return output;
	}

	bool isBlank(const std::string& text) {
		return text.find_first_not_of(text::whitespace) == text::npos;
	}
}

ftResult ftResult::nothing(const std::string& sentence) {
	ftResult result;
	result.verdict = sentence;
	result.noResult = true;
	result.exit = FT_NO_MATCH;
	result.files = Strings();
	return result;
}

ftResult ftResult::fromRecord(const Json& record, const std::string& errors) {
	ftResult result;
	result.verdict = record["verdict"].text();
	result.notes = record["notes"].texts();
	result.body = bodyIn(record["output"].text(), result.verdict, result.notes);
	if(!errors.empty()) result.body = text::trimRight(result.body, "\n") + "\n" + errors;
	result.data = record["data"].text();
	result.files = record["files"].texts();
	result.folders = record["folders"].texts();
	result.exit = static_cast<int>(record["exit"].integer());
	result.noResult = record["noResult"].truthy();
	return result;
}

ftResult ftResult::joined(const std::string& verdict, const std::vector<ftResult>& parts,
		const std::string& delimiter) {
	ftResult joined;
	joined.verdict = verdict;
	Strings shown;
	Strings files;
	bool listsFiles = true;
	for(const ftResult& part : parts) {
		shown.push_back(part.withoutNotes());
		joined.data += part.data;
		givenValue::append(joined.notes, part.attributedNotes());
		if(!part.files) listsFiles = false;
		givenValue::append(files, part.files.value_or(Strings()));
	}
	joined.notes = givenValue::distinct(joined.notes);
	if(listsFiles) joined.files = givenValue::distinct(files);
	joined.body = text::join(delimiter, shown);
	return joined;
}

// The notes, each beginning with the file it is about when the result read one and does not say so.
Strings ftResult::attributedNotes() const {
	if(source.empty()) return notes;
	Strings attributed;
	for(const std::string& note : notes) {
		if(text::startsWith(note, source + ":")) {
			attributed.push_back(note);
		} else {
			attributed.push_back(source + ": " + note);
		}
	}
	return attributed;
}

std::string ftResult::text() const {
	Strings lines;
	const std::string shown = withoutNotes();
	if(!shown.empty()) lines.push_back(shown);
	for(const std::string& note : notes) lines.push_back(NOTE_PREFIX + note);
	return text::join("\n", lines);
}

std::string ftResult::withoutNotes() const {
	if(isBlank(body)) return verdict;
	const std::string shown = text::trimRight(body, "\n");
	if(verdict.empty()) return shown;
	return verdict + "\n" + shown;
}
