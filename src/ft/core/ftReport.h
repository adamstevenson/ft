#pragma once
#include "json.h"
#include "orderedMap.h"
#include "text.h"

#include <optional>
#include <string>
#include <vector>

// Where a tool's output goes, in the one shape every ft tool answers in: a verdict sentence first, saying what
// happened; then rows (the text shown and the raw data a pipe step reads) and labels (headers and separators,
// shown only) in the order given; then the notes (caps, "N more", advisories), each printed as "note: ..." after
// every row. A tool that ran fine and found nothing answers with noResult instead: its sentence is the whole reply,
// exit 2, save for the few lines of input a search that found nothing may show under it (noResultShowing).
// On the CLI the parts print as they come, the notes at the end. Under --records they are also kept apart,
// and recordJson() gives output (exactly what the CLI prints), the verdict, data, notes and the files the
// rows name. The order is enforced here, so a tool that breaks it fails its tests instead of misleading a reader.
class ftReport {
public:
	static constexpr const char* NOTE_PREFIX = "note: ";
	// Ends the verdict of a change that succeeded, so the change is not checked with another call.
	static constexpr const char* DONE = "; done, no need to check";

	static void start(bool recording);

	// "size was read as +4096, without the quotes around it", once however often it is said.
	static void reading(const std::string& text);

	// What happened, in one plain sentence: the first line of every answer, given once.
	static void verdict(const std::string& sentence);
	// The tool ran correctly and found nothing: the sentence is the whole reply, and the exit, returned for the
	// tool to pass on, is 2. Labels a holding tool printed go with the rows it never had.
	static int noResult(const std::string& sentence);
	// noResult with lines shown under its sentence: the first lines of what a search found nothing in, so the
	// next call can fit its pattern to them. They are shown, never data.
	static int noResultShowing(const std::string& sentence, const Strings& lines);
	// Rows, labels, notes and files given from here on wait for the verdict, which prints first.
	static void hold();

	// One record: the text shown, and its raw data for a pipe step ('' shown keeps data only).
	static void row(std::string_view shown, std::string_view data);
	// Whether data is kept, so a tool need not put together what nobody reads.
	static bool keepsData();
	static void label(std::string_view text);
	// Printed after every row, whenever it is given, so a tool may note a thing before its verdict. '' is no note, as
	// toolMentions::advice() leaves of one that names a tool the user turned off.
	static void note(const std::string& text);
	// A file a row names, for a pipe:"files" step; never printed, so it may come at any time.
	static void file(const std::string& path);
	// A folder a row names, which a pipe:"files" step passes on to the tools that read folders.
	static void folder(const std::string& path);

	// A tool that returned without an error has answered: with a verdict, or with noResult.
	static void requireAnswer(const std::string& tool);

	// A tool that may answer twice (a search run again with its pattern read another way) keeps what it shows
	// from here on until release(), so the answer that stands is the only one printed.
	static void defer();
	// Prints what defer() kept back, on the CLI; under --records it is already the output.
	static void release();

	struct waitingPart {
		bool isRow;
		std::string shown;
		std::string data;
	};

	struct answer {
		bool holding = false;
		std::vector<waitingPart> held;
		std::optional<std::string> verdict;
		bool noResult = false;
		long long rowCount = 0;
		std::string output;
		std::string data;
		Strings notes;
		orderedMap<std::string, bool> files;
		orderedMap<std::string, bool> folders;
		Strings sample;
		// Where in output the verdict starts, so amendVerdict() can add to it.
		std::size_t verdictAt = 0;
	};

	// The answer given so far, to withdraw to while the answer is kept back.
	static answer answerSoFar();
	static void withdrawTo(const answer& earlier);
	// Adds a clause to the end of the verdict already given, while the answer is still kept back.
	static void amendVerdict(const std::string& clause);

	// The notes, after every row: printed on the CLI, added to the output under --records. What defer() kept
	// back is printed first, even when the tool stopped on an error.
	static void finish();
	// Bytes that are not UTF-8 are replaced, since JSON cannot carry them.
	static std::string recordJson(int exitCode);
	// The same record with output and data after it as they are, which takes a fraction of the time for a long answer.
	static void printRawRecord(int exitCode);
	// The record printRawRecord() printed, null for any other text.
	static Json readRawRecord(std::string_view printed);
};
