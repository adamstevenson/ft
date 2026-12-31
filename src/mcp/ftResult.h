#pragma once
#include "json.h"
#include "text.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// What every tool answers with, ft-backed or not: a verdict sentence saying what happened, the text shown below
// it, the data a next ft_pipe step reads, the notes (caps, truncations, advisories), the files it names, and its
// exit code. A tool that ran fine and found nothing has noResult: its sentence is the whole reply. text() is the
// ONE renderer of what the model is shown, so every tool's reply has the same layout: the verdict, the body, then a
// "note: ..." line per note.
struct ftResult {
	static constexpr const char* NOTE_PREFIX = "note: ";

	std::string verdict;
	std::string body;
	std::string data;
	Strings notes;
	// Nothing when the tool keeps no list of its own, so a pipe:"files" step reads paths out of its text.
	std::optional<Strings> files;
	// The folders a listing named, which a pipe passes on only to the tools that read folders.
	Strings folders;
	// The body before alike blocks in it were folded, '' when nothing was folded. A filter sifts it in place of body.
	std::string unfoldedBody;
	// What a program wrote to stderr (ft_run, ft_exec, ft_git), kept out of its data; '' for any other tool. Of a long
	// one it is the end, and earlierErrors what came before that, which only a filter reads (cappedRun::whole).
	std::string errors;
	std::string earlierErrors;
	// Whether the body shows only the first part of what a program wrote, which the data holds (cappedRun::uncut).
	bool isCut = false;
	// How many bytes a program wrote to stdout after those the data holds.
	long long lostBytes = 0;
	// How many bytes a program wrote to stderr before those that were kept.
	long long errorsLost = 0;
	// The folder a program of ft_run, ft_exec or ft_git ran in, '' for any other result.
	std::string ranIn;
	// The whole answer that refused the call or a part of it, which the advisors keep; '' for a call that did all it was
	// asked. A reply is marked as an error only when the whole call was refused.
	std::string refusal;
	bool isRefused = false;
	int exit = 0;
	bool noResult = false;
	// Whether a program (ft_run, ft_exec, ft_git) was given no input and tried to read some.
	bool missedInput = false;
	// Which run this was of its program with these arguments in the session, from 1; 0 where runs are not numbered.
	long long sessionRun = 0;
	// The file this result read, as the reply names it, when it read one; joined() names it in each note.
	std::string source;
	// Whether the text may hold a block for each of several files, whose lines a filter then leads with their file.
	// What a program wrote never does: its paragraphs only look so.
	bool hasSeveralSources = false;
	// The same answer in about so many bytes, where its tool can choose what to leave out (replyBudget).
	std::function<ftResult(std::size_t bytes)> within;

	// Ran fine and found nothing, said in one sentence.
	static ftResult nothing(const std::string& sentence);
	// An ft call's record (ft --records): its output is verdict, body and note lines, so the body is what lies
	// between them. What the call printed on stderr ends the body.
	static ftResult fromRecord(const Json& record, const std::string& errors);
	// Several results as one, as ft_show's reads and a one-file tool's piped files are: each part's verdict and body
	// in order, the delimiter between them, under a verdict of its own; the parts' data, notes and files gathered.
	// The notes come last, as every reply's do, so a part that read a file names it in each of its notes: a note
	// about one file never reads as one about another.
	static ftResult joined(const std::string& verdict, const std::vector<ftResult>& parts, const std::string& delimiter);

	std::string text() const;
	// The verdict and the body, for a reply that shows the notes elsewhere.
	std::string withoutNotes() const;

private:
	Strings attributedNotes() const;
};
