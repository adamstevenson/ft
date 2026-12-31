#include "ftReport.h"

#include "encoding.h"
#include "fail.h"
#include "process.h"

namespace {
	ftReport::answer current;
	bool isRecording = false;
	// Set while a tool may answer twice: what it shows stays in the output until release().
	bool isDeferring = false;
	// How the call's values were read where that differs from how they were given. They print as notes after the
	// answer, merged in by finish(), so a noResult, which takes no note of its own, shows them too.
	orderedMap<std::string, bool> readings;

	[[noreturn]] void misuse(const std::string& what) {
		fail("internal: " + what + "; a tool answers verdict first, then rows and labels, then notes");
	}

	void show(std::string_view text) {
		if(isRecording || isDeferring) {
			current.output += text;
		} else {
			console::out(text);
		}
	}

	// One line, as the verdict must be: a file it names may have a line break in its name.
	std::string sentenceOf(const std::string& text) {
		const std::string sentence = text::replace("\n", "\\n", text::trimRight(text, "\n"));
		if(sentence.empty()) misuse("a verdict must not be empty");
		return sentence;
	}

	void requireOpen(const std::string& kind) {
		if(current.noResult) misuse("a " + kind + " after noResult, which is the whole reply");
	}

	// Before the verdict a row or label is held when the tool asked for that, and is a mistake otherwise;
	// after noResult every part is.
	bool mustWait(const std::string& kind) {
		requireOpen(kind);
		if(current.verdict) return false;
		if(!current.holding) misuse("a " + kind + " before the verdict");
		return true;
	}

	void showVerdict(const std::string& sentence) {
		current.verdict = sentenceOf(sentence);
		current.verdictAt = current.output.size();
		show(*current.verdict);
		show("\n");
		current.holding = false;
	}

	// The record as one line of JSON, with these for its output and data.
	std::string recordLine(int exitCode, const Json& output, const Json& data) {
		Json verdict;
		if(current.verdict) verdict = *current.verdict;
		const Json record = Json::object({
			{"exit", exitCode},
			{"verdict", verdict},
			{"noResult", current.noResult},
			{"output", output},
			{"data", data},
			{"notes", current.notes},
			{"files", current.files.keys()},
			{"folders", current.folders.keys()},
			{"sample", current.sample},
		});
		Json::Style style = Json::PLAIN;
		style.replacesInvalid = true;
		return record.encoded(style).value_or("") + "\n";
	}
}

void ftReport::start(bool recording) {
	current = answer();
	readings.clear();
	isRecording = recording;
	isDeferring = false;
}

void ftReport::reading(const std::string& text) {
	readings[text] = true;
}

void ftReport::verdict(const std::string& sentence) {
	if(current.verdict) misuse("a second verdict");
	showVerdict(sentence);
	std::vector<waitingPart> held;
	held.swap(current.held);
	for(const waitingPart& part : held) {
		if(part.isRow) {
			row(part.shown, part.data);
		} else {
			label(part.shown);
		}
	}
}

int ftReport::noResult(const std::string& sentence) {
	const bool hasSaid = current.verdict || current.rowCount > 0 || !current.notes.empty();
	if(hasSaid) misuse("noResult after output");
	current.held.clear();
	showVerdict(sentence);
	current.noResult = true;
	return FT_NO_MATCH;
}

int ftReport::noResultShowing(const std::string& sentence, const Strings& lines) {
	const int exitCode = noResult(sentence);
	current.sample = lines;
	for(const std::string& line : lines) {
		show(line);
		show("\n");
	}
	return exitCode;
}

void ftReport::hold() {
	if(current.verdict) misuse("hold after the verdict");
	current.holding = true;
}

void ftReport::row(std::string_view shown, std::string_view data) {
	if(mustWait("row")) {
		current.held.push_back({true, std::string(shown), std::string(data)});
		return;
	}
	current.rowCount++;
	show(shown);
	if(isRecording) current.data += data;
}

bool ftReport::keepsData() {
	return isRecording;
}

void ftReport::label(std::string_view text) {
	if(mustWait("label")) {
		current.held.push_back({false, std::string(text), ""});
		return;
	}
	show(text);
}

void ftReport::note(const std::string& text) {
	if(text.empty()) return;
	requireOpen("note");
	current.notes.push_back(text::trim(text));
}

void ftReport::file(const std::string& path) {
	requireOpen("file");
	if(isRecording) current.files[path] = true;
}

void ftReport::folder(const std::string& path) {
	requireOpen("folder");
	if(isRecording) current.folders[path] = true;
}

void ftReport::requireAnswer(const std::string& tool) {
	if(!current.verdict) misuse("ft " + tool + " returned without a verdict");
}

void ftReport::defer() {
	isDeferring = true;
}

void ftReport::release() {
	if(!isDeferring) return;
	isDeferring = false;
	if(isRecording) return;
	console::out(current.output);
	current.output.clear();
}

ftReport::answer ftReport::answerSoFar() {
	return current;
}

void ftReport::withdrawTo(const answer& earlier) {
	current = earlier;
}

void ftReport::amendVerdict(const std::string& clause) {
	if(!isDeferring || !current.verdict) misuse("a verdict amended after it was printed");
	current.output.insert(current.verdictAt + current.verdict->size(), clause);
	*current.verdict += clause;
}

void ftReport::finish() {
	release();
	for(const std::string& reading : readings.keys()) current.notes.push_back(reading);
	readings.clear();
	for(const std::string& note : current.notes) show(NOTE_PREFIX + note + "\n");
}

std::string ftReport::recordJson(int exitCode) {
	return recordLine(exitCode, current.output, current.data);
}

void ftReport::printRawRecord(int exitCode) {
	for(std::string* text : {&current.output, &current.data}) {
		if(!encoding::isUtf8(*text)) *text = encoding::scrubbed(*text);
	}
	console::out(recordLine(exitCode, current.output.size(), current.data.size()));
	console::out(current.output);
	console::out(current.data);
}

Json ftReport::readRawRecord(std::string_view printed) {
	const std::size_t lineEnd = printed.find('\n');
	if(lineEnd == text::npos) return Json();
	Json record = Json::parse(printed.substr(0, lineEnd)).value;
	if(!record.isObject()) return Json();
	if(!record["output"].isInteger() || !record["data"].isInteger()) return Json();
	const std::string_view texts = printed.substr(lineEnd + 1);
	const std::size_t outputSize = static_cast<std::size_t>(record["output"].integer());
	const std::size_t dataSize = static_cast<std::size_t>(record["data"].integer());
	// Of an ft that was stopped while it printed, only a part has come.
	if(outputSize > texts.size() || texts.size() - outputSize != dataSize) return Json();
	record["output"] = std::string(texts.substr(0, outputSize));
	record["data"] = std::string(texts.substr(outputSize));
	return record;
}
