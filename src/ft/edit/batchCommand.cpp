#include "addedDeclarations.h"
#include "argParser.h"
#include "batchEdits.h"
#include "commands.h"
#include "diffPrinter.h"
#include "editGuards.h"
#include "editOptions.h"
#include "encoding.h"
#include "fail.h"
#include "fileProbe.h"
#include "files.h"
#include "ftReport.h"
#include "heldFile.h"
#include "leadingMark.h"
#include "legacyCharset.h"
#include "renamesAcross.h"
#include "shownPath.h"
#include "streamWriter.h"
#include "temporaryFile.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <set>

namespace {
	// A file read for its edits: LF text in UTF-8, whatever its line endings and charset, which are put back as it is
	// written, as is a byte order mark.
	struct openedFile {
		std::string path;
		// Nothing for a dry run, which writes nothing that could be lost.
		std::optional<heldFile> held;
		std::string text;
		lineHistory lines;
		std::string charset;
		bool hasMark = false;

		openedFile(const std::string& path, const flagValues& flags) : path(path) {
			if(!flags.has("--dry")) held.emplace(path);
		}

		// Of a text that these edits left, which is handed over: a large one is not to be held twice.
		std::string bytesOf(const lineHistory& editedLines, std::string updated) const {
			if(!charset.empty()) updated = legacyCharset::fromUtf8(updated, charset, path);
			if(hasMark && leadingMark::lengthIn(updated) == 0) updated.insert(0, encoding::BYTE_ORDER_MARK);
			return editedLines.bytesOf(std::move(updated));
		}

		// Puts the bytes in the file's place: what that changed beside them.
		std::string takeOver(std::string_view bytes) const {
			streamWriter writer(path, "");
			writer.writeRaw(bytes);
			writer.settle();
			if(held) held->requireUnchanged();
			return writer.commit();
		}
	};

	// What became of one file.
	struct fileOutcome {
		std::string path;
		long long editCount = 0;
		bool isChanged = false;
		std::string diff;
		// The charset the file keeps when text was put in it, '' otherwise.
		std::string charset;
		// Where the edits put each declaration they added, '' when they added none.
		std::string placement;
		// One per slip an edit looks like.
		Strings checks;
		// What the edits did beyond their words.
		Strings notes;
		// Where the edits pinned by a line ended up, '' when none was.
		std::string landed;
		// The names that other files of the batch renamed and this one still has.
		std::vector<renamesAcross::leftover> leftovers;
		// replacedFile::changeNote().
		std::string replacing;
	};

	struct failedFile {
		std::string path;
		std::string reason;
	};

	struct batchOutcome {
		std::vector<fileOutcome> written;
		std::vector<failedFile> failed;
		// What is to be checked beyond the files written.
		Strings checks;

		int exitCode() const {
			if(failed.empty()) return FT_OK;
			return FT_NO_MATCH;
		}
	};

	// Whether an edit is to find the byte order mark, which the others do not see.
	bool seekMark(const std::vector<batchSegment>& segments) {
		return std::ranges::any_of(segments, [](const batchSegment& segment) {
			if(segment.directive == "with" || segment.address) return false;
			if(segment.isRegex) return leadingMark::isNamedInPattern(segment.text);
			return leadingMark::isNamedIn(segment.text);
		});
	}

	void readForEdit(openedFile& opened, const std::vector<batchSegment>& segments) {
		std::optional<std::string> content = files::read(opened.path);
		if(!content) fail("cannot read: " + opened.path + ": " + files::lastProblem());
		editGuards::requireWritable(opened.path);
		const std::size_t markLength = leadingMark::lengthIn(*content);
		opened.hasMark = markLength > 0 && !seekMark(segments);
		if(opened.hasMark) content->erase(0, markLength);
		const bool hasCrlf = text::contains(*content, "\r\n");
		if(hasCrlf || batchEdits::nameLines(segments)) opened.lines = lineHistory(*content);
		if(hasCrlf) {
			opened.text = text::replace("\r\n", "\n", *content);
		} else {
			opened.text = std::move(*content);
		}
		opened.charset = legacyCharset::keptBy(opened.text);
		if(!opened.charset.empty()) opened.text = legacyCharset::toUtf8(opened.text, opened.charset);
	}

	// The diff of the file against its new bytes, as UTF-8 text.
	std::string diffAgainst(const openedFile& file, const std::string& updatedBytes) {
		const temporaryFile updated("ft-batch-");
		if(updated.path().empty() || !files::write(updated.path(), updatedBytes)) {
			fail("cannot make the diff: " + files::lastProblem() + " in " + files::temporaryFolder());
		}
		const std::string diff = diffPrinter::diff(file.path, file.path, updated.path());
		if(file.charset.empty()) return diff;
		return legacyCharset::toUtf8(diff, file.charset);
	}

	// Whether an edit writes text that is not the same in any charset.
	bool encodesText(const std::vector<batchSegment>& segments) {
		return std::ranges::any_of(segments, [](const batchSegment& segment) {
			return segment.directive == "with" && legacyCharset::changes(segment.text);
		});
	}

	fileOutcome makeEdits(openedFile& file, const std::vector<batchSegment>& segments, const renamesAcross& renames,
		const flagValues& flags) {
		batchEdits::outcome edited = batchEdits::apply(file.text, std::move(file.lines), segments, file.path, flags);
		fileOutcome outcome;
		outcome.path = file.path;
		outcome.editCount = edited.editCount;
		outcome.isChanged = edited.updated != file.text;
		if(encodesText(segments)) outcome.charset = file.charset;
		outcome.placement = addedDeclarations::words(file.path, file.text, edited.updated);
		outcome.checks = edited.checks;
		outcome.notes = edited.notes;
		outcome.landed = edited.landed;
		outcome.leftovers = renames.leftIn(file.path, file.text, edited.updated);
		if(!outcome.isChanged) return outcome;
		const std::string bytes = file.bytesOf(edited.lines, std::move(edited.updated));
		editGuards::requireParses(file.path, bytes, "result", flags);
		if(flags.has("--diff")) outcome.diff = diffAgainst(file, bytes);
		if(flags.has("--dry")) return outcome;
		outcome.replacing = file.takeOver(bytes);
		return outcome;
	}

	// Edits and writes one file, which stays as it was when an anchor misses or the result would not parse. Measured:
	// Haiku 4.5 was refused twice for the indentation of a line, and told of its brace only once that was written.
	fileOutcome editFile(const std::string& path, const std::vector<batchSegment>& segments, const renamesAcross& renames,
		const flagValues& flags) {
		openedFile file(fileProbe::probe(path).path(), flags);
		readForEdit(file, segments);
		fileOutcome outcome;
		const std::optional<ftError> error = failureOf([&]() { outcome = makeEdits(file, segments, renames, flags); });
		if(error) fail(error->message + batchEdits::habitWords(file.text, segments), error->exitCode);
		return outcome;
	}

	// The names each file's edits rename. What is wrong with a file or its edits is told when it is edited.
	renamesAcross renamesIn(const std::vector<batchSegment>& segments, const Strings& paths, const batchScope& scope) {
		renamesAcross renames;
		if(paths.size() < 2) return renames;
		for(const std::string& given : paths) {
			failureOf([&]() {
				renames.add(fileProbe::probe(given).path(), batchEdits::renamedIn(batchSegments::forFile(segments, given, scope)));
			});
		}
		return renames;
	}

	// Once it is known which files were written.
	void checkRenames(batchOutcome& outcome, const renamesAcross& renames) {
		Strings written;
		for(const fileOutcome& file : outcome.written) written.push_back(file.path);
		for(fileOutcome& file : outcome.written) {
			for(const renamesAcross::leftover& left : file.leftovers) {
				const std::string words = left.words(written);
				if(!words.empty()) file.checks.push_back(words);
			}
		}
		outcome.checks = renames.elsewhere(written);
	}

	// A miss in one file leaves that file untouched and never keeps the others from being written.
	batchOutcome editEach(const Strings& paths, const flagValues& flags) {
		const std::vector<batchSegment> segments = batchSegments::read();
		const batchScope scope(paths);
		batchSegments::requireFiltersUsed(segments, scope);
		const renamesAcross renames = renamesIn(segments, paths, scope);
		batchOutcome outcome;
		for(const std::string& path : paths) {
			const std::optional<ftError> error = failureOf([&]() {
				outcome.written.push_back(editFile(path, batchSegments::forFile(segments, path, scope), renames, flags));
			});
			if(error) outcome.failed.push_back({path, error->message});
		}
		checkRenames(outcome, renames);
		return outcome;
	}

	void noteEdits(const fileOutcome& outcome) {
		const std::string shown = shownPath::of(outcome.path);
		for(const std::string& check : outcome.checks) ftReport::note(shown + " " + check);
		if(!outcome.placement.empty()) ftReport::note(shown + ": " + outcome.placement);
		for(const std::string& done : outcome.notes) ftReport::note(shown + " " + done);
		if(!outcome.replacing.empty()) ftReport::note(outcome.replacing);
	}

	std::string verdictOnOne(const fileOutcome& outcome, bool isDry) {
		const std::string edits = std::to_string(outcome.editCount) + " edit(s)";
		if(!outcome.isChanged) return outcome.path + ": " + edits + " produced no change";
		if(isDry) return "ft batch: dry run — " + edits + " to " + outcome.path + ", nothing written";
		return "ft batch: " + edits + " applied to " + outcome.path;
	}

	int runOne(const std::string& path, const flagValues& flags) {
		// A path that cannot be edited is refused before the batch is read, and the content is read after it: the batch
		// may take its time to arrive, and what is written to the file meanwhile must not be lost.
		fileProbe::probe(path);
		const std::vector<batchSegment> segments = batchSegments::read();
		batchSegments::requireFiltersUsed(segments, batchScope({path}));
		const bool isDry = flags.has("--dry");
		flagValues editFlags = flags;
		// A preview shows the result even when it would not parse.
		if(isDry) editFlags.set("--allow-invalid");
		const fileOutcome outcome = editFile(path, segments, renamesAcross(), editFlags);
		ftReport::verdict(verdictOnOne(outcome, isDry));
		std::string changes = "0";
		if(outcome.isChanged) changes = std::to_string(outcome.editCount);
		ftReport::row("", shownPath::onOneLine(outcome.path) + "\t" + changes + "\n");
		if(outcome.isChanged) {
			ftReport::label(outcome.diff);
			if(!outcome.charset.empty()) ftReport::note(legacyCharset::keptNote(outcome.charset));
			if(!isDry) ftReport::file(outcome.path);
		}
		noteEdits(outcome);
		return FT_OK;
	}

	std::string verdictOnMany(const batchOutcome& outcome, bool isDry) {
		std::size_t changed = 0;
		long long edits = 0;
		for(const fileOutcome& file : outcome.written) {
			if(!file.isChanged) continue;
			changed++;
			edits += file.editCount;
		}
		const std::string changedFiles = std::to_string(changed) + " file(s)";
		const std::string editsAcross = std::to_string(edits) + " edit(s) across " + changedFiles;
		if(!outcome.failed.empty()) {
			std::string wrote = "wrote ";
			if(isDry) wrote = "would write ";
			return "ft batch: FAILURE — " + wrote + changedFiles + ", " + std::to_string(outcome.failed.size())
				+ " FAILED (not written); fix and resend ONLY those";
		}
		if(changed == 0) return "no file changed";
		if(isDry) return "ft batch: dry run — " + editsAcross + ", nothing written";
		return "ft batch: SUCCESS — " + editsAcross;
	}

	// The verdict, a row per changed file with its diff, then a row per failed file with why, so the caller sends
	// only those again.
	int runMany(const Strings& paths, const flagValues& flags) {
		const batchOutcome outcome = editEach(paths, flags);
		const bool isDry = flags.has("--dry");
		ftReport::verdict(verdictOnMany(outcome, isDry));
		for(const fileOutcome& file : outcome.written) {
			if(!file.isChanged) continue;
			const std::string edits = std::to_string(file.editCount);
			const std::string name = shownPath::onOneLine(file.path);
			ftReport::row(name + ": " + edits + " edit(s)\n", name + "\t" + edits + "\n");
			if(!isDry) ftReport::file(file.path);
			ftReport::label(file.diff);
			if(!file.charset.empty()) ftReport::note(file.path + ": " + legacyCharset::keptNote(file.charset));
			noteEdits(file);
		}
		for(const std::string& check : outcome.checks) ftReport::note(check);
		for(const failedFile& file : outcome.failed) {
			const std::string name = shownPath::onOneLine(file.path);
			ftReport::row("  FAILED " + name + ": " + file.reason + "\n", name + "\tFAILED\n");
		}
		return outcome.exitCode();
	}

	// One file in the JSON. What is still to be checked has a field of its own and comes without the all-clear: in one
	// note with it, or below the JSON, it was read past.
	Json jsonOf(const fileOutcome& file, bool isDry) {
		std::string changed = "changed";
		if(isDry) changed = "would_change";
		Json shown = Json::object({{"file", file.path}, {"edits", file.editCount}, {changed, file.isChanged}});
		Strings checks = file.checks;
		if(!file.placement.empty()) checks.push_back(file.placement);
		if(!file.landed.empty()) shown["landed"] = file.landed;
		if(!checks.empty()) shown["check"] = checks;
		Strings notes;
		if(checks.empty() && !isDry) notes.push_back("file state is current in your context — no need to Read it back");
		notes.insert(notes.end(), file.notes.begin(), file.notes.end());
		if(!file.charset.empty()) notes.push_back(legacyCharset::keptNote(file.charset));
		if(!notes.empty()) shown["note"] = text::join("; ", notes);
		return shown;
	}

	// The same run answered as one JSON object, for the MCP server.
	int runStructured(const Strings& paths, const flagValues& flags) {
		const batchOutcome outcome = editEach(paths, flags);
		const bool isDry = flags.has("--dry");
		Json written = Json::list();
		std::string diff;
		for(const fileOutcome& file : outcome.written) {
			written.push(jsonOf(file, isDry));
			diff += diffPrinter::withNewLineNumbers(file.diff);
		}
		Json failed = Json::list();
		for(const failedFile& file : outcome.failed) {
			failed.push(Json::object({{"file", file.path}, {"reason", file.reason}}));
		}
		std::string status = "success";
		if(!outcome.failed.empty()) status = "failure";
		std::string writtenKey = "written";
		std::string writtenWords = " written, ";
		if(isDry) {
			writtenKey = "would_write";
			writtenWords = " would be written, ";
		}
		Json result = Json::object({{"status", status}});
		if(isDry) result["dry"] = true;
		result[writtenKey] = written;
		if(!outcome.checks.empty()) result["check"] = outcome.checks;
		result["failed"] = failed;
		if(flags.has("--diff")) result["diff"] = diff;
		const std::string shown = result.plain() + "\n";
		ftReport::verdict("ft batch: " + status + " — "
			+ quantity::of(outcome.written.size(), "file", "files")
			+ writtenWords + std::to_string(outcome.failed.size()) + " failed");
		ftReport::row(shown, shown);
		for(const fileOutcome& file : outcome.written) {
			if(!file.replacing.empty()) ftReport::note(file.replacing);
		}
		return outcome.exitCode();
	}

	// Every edit would be made in it twice.
	void refuseRepeats(const Strings& paths) {
		std::set<std::string> seen;
		for(const std::string& path : paths) {
			if(seen.insert(files::resolved(path).value_or(path)).second) continue;
			fail(shownPath::of(path) + " is given twice in one batch; give each file once, with all its edits — "
				"nothing was written");
		}
	}

	class batchCommand : public ftCommand {
	public:
		std::string name() const override { return "batch"; }
		std::string summary() const override { return "apply many anchored edits across one or more files atomically"; }
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::batch() {
	return std::make_unique<batchCommand>();
}

std::string batchCommand::helpText() const {
	return "usage: ft batch [flags] <file...>       ALL flags come before the files\n\n"
		"Applies many edits from stdin. Several files may be given: the payload\n"
		"is applied to each, atomicity is PER FILE (a miss in one file leaves\n"
		"only that file untouched and reports it, the others still apply).\n\n"
		"--expand substitutes {file} {basename} {stem} {ext} {dir} in the\n"
		"replacement text, so one call can write per-file values.\n\n"
		"GRAMMAR — every boundary line names its command:\n"
		"  <boundary> replace         next section is the anchor; needs a 'with'\n"
		"                             (a LINE address 'replace L10-20' needs NO 'with' —\n"
		"                             the section right after it IS the replacement)\n"
		"  <boundary> with            next section is the replacement / added text\n"
		"  <boundary> delete          next section is the anchor; takes NO 'with'\n"
		"  <boundary>                 bare: OPTIONAL closing terminator only\n\n"
		"Any anchor command may carry a LINE HINT: 'replace @120'. The anchor\n"
		"must then match near that line; ONE nearby match wins even if the\n"
		"text repeats elsewhere, so a short anchor + hint replaces a long\n"
		"anchor built for uniqueness. 'replace all' takes every occurrence of\n"
		"the anchor. 'replace re' takes the anchor for a pattern and the\n"
		"replacement for the WHOLE new line of the one it matches, less one\n"
		"line break at its end; 're @120' names one of several, 're all'\n"
		"takes each.\n\n"
		"Any command may be scoped to a subset of the files:\n"
		"  <boundary> replace in *.php      only files whose name matches\n"
		"  <boundary> delete in config.php  only that file\n"
		"A filter that is the path of one of the files is for that one alone.\n"
		"An unscoped rule applies to every file. A filter matching NO file is\n"
		"an error, so a typo cannot silently skip work.\n\n"
		"RULES, all enforced:\n"
		"  1. The FIRST line declares the boundary AND its first command.\n"
		"  2. Prefer a 16+ character boundary (@@ft-<12 hex>@@, fresh per call)\n"
		"     so it cannot occur in the content; a shorter one is accepted when\n"
		"     the payload parses cleanly, and on a parse error the REAL error is\n"
		"     shown with a note that a short boundary may be the cause.\n"
		"  3. Every boundary line names a command. The only exception is a\n"
		"     bare boundary as the final line, which just ends the payload.\n"
		"  4. An ANCHOR replace must be followed by a 'with' section; a LINE-\n"
		"     addressed replace (replace L10-20) takes the following lines as the\n"
		"     replacement directly, no 'with'. delete never takes a 'with'.\n"
		"  5. Each anchor must match EXACTLY ONCE. Zero or several matches,\n"
		"     or two edits overlapping (on the SAME line they may stand side by\n"
		"     side), refuses that FILE — it is left untouched, never\n"
		"     half-written; other files still apply.\n\n"
		"EXAMPLE — copy this shape:\n"
		"  ft batch src/app.php <<'EOF'\n"
		"  @@ft-9f3c1a77b204@@ replace\n"
		"  $total = 0;\n"
		"  @@ft-9f3c1a77b204@@ with\n"
		"  $total = getTotal();\n"
		"  @@ft-9f3c1a77b204@@ delete\n"
		"  $unused = 1;\n"
		"  @@ft-9f3c1a77b204@@\n"
		"  EOF\n\n"
		"Edits apply IN ORDER against a running buffer, so a later edit sees\n"
		"an earlier one's result and two edits may touch the SAME line. Anchors\n"
		"match EXACTLY — byte for byte, whitespace included — so copy each anchor\n"
		"with its real leading tabs/spaces; a whitespace mismatch is a HARD MISS,\n"
		"not a loose match. The replacement is written VERBATIM (no re-indentation),\n"
		"so indent it yourself. A block delete DOES tidy spacing: it collapses a\n"
		"doubled blank line it would expose down to one, so a removed block leaves\n"
		"clean spacing on its own. The result is syntax-checked BEFORE writing.\n\n"
		"Line numbers (replace L10-20, delete L10-20) are ORIGINAL-file\n"
		"relative and ORDER-FREE: ft shifts each address for the edits above\n"
		"it, so line-addressed edits may be listed in ANY order and never need\n"
		"hand-adjusting for an earlier insert or delete. If any anchor in a file\n"
		"is missing, ambiguous, or an edit cannot apply, that FILE is left\n"
		"untouched (the others still apply).\n\n"
		"The answer names each file written; --diff adds the diff.\n\n"
		+ argParser::optionsHelp(spec());
}

Json batchCommand::spec() const {
	return Json::object({
		{"tool", "batch"},
		{"records", true},
		{"input", nullptr},
		{"data", "path, edits"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/notes.txt"})}, {"expect", "result"},
			{"stdin", "@@ft-0123456789ab@@ replace\nalpha 1\n@@ft-0123456789ab@@ with\nomega 1\n@@ft-0123456789ab@@\n"}})})},
		{"description", "Edit files: the WHOLE change, every file, in ONE call, "
			"as a MAP { \"<file>\": [ {op, anchor, with}, ... ] }, ops in order."
			" Call it FIRST with text you already have (a spec's ORIGINAL block, "
			+ toolMentions::advice("an ft_grep line, ") + "an earlier read) pasted verbatim as the anchor:"
			" do NOT read the file to check it; a missing anchor refuses that file and writes nothing. "
			"with replaces the anchor VERBATIM, no"
			" re-indentation: a line you add carries its own exact leading tabs or spaces. "
			"op=delete removes the anchor. hint=<line> pins a"
			" repeating anchor, all=true takes each; regex=true makes it a PCRE. "
			"Atomic per file: resend a refused file with all"
			" its ops. A written file is current: do not re-read it."},
		{"params", Json::object({
			{"dry", editOptions::flag("--dry", "Report, write nothing")},
			{"allow_invalid", editOptions::allowInvalid()},
			{"expand", editOptions::flag("--expand", "Fill {file} {basename} {stem} {ext} {dir} in each with")},
			{"diff", editOptions::diff()},
			{"json", Json::object({{"type", "boolean"}, {"cli", "--json"}, {"mcp", false},
				{"description", "Emit a JSON result {status, written, failed}; add --diff to include the diff"}})},
		})},
		// The MCP face takes the edits as a map and not as flags: these go into the tool's schema over the flags.
		{"mcpSchema", Json::object({
			{"description", "File paths, each with its ops; base, dry, expand and allow_invalid beside them"},
			{"additionalProperties", Json::object({
				{"type", Json::list({"array", "string"})},
				{"description", "One file's ops, in order"},
				{"items", Json::object({
					{"type", "object"},
					{"properties", Json::object({
						{"op", Json::object({{"type", "string"}, {"enum", Json::list({"replace", "delete"})}})},
						{"anchor", Json::object({{"type", "string"},
							{"description", "REQUIRED: the exact text at the edit site, whitespace included"}})},
						{"regex", Json::object({{"type", "boolean"}, {"description", "anchor is a PCRE; with is the whole new line"}})},
						{"all", Json::object({{"type", "boolean"}, {"description", "Every match"}})},
						{"with", Json::object({{"type", "string"}, {"description", "The replacement, verbatim; omit for delete"}})},
						{"hint", Json::object({{"type", "integer"},
							{"description", "Line number of a repeating anchor in the file before this call"}})},
					})},
					{"required", Json::list({"op"})},
				})},
			})},
		})},
	});
}

int batchCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	if(parsed.positional.empty()) fail("usage: ft batch [flags] <file...>");
	refuseRepeats(parsed.positional);
	if(parsed.flags.has("--json")) return runStructured(parsed.positional, parsed.flags);
	if(parsed.positional.size() > 1) return runMany(parsed.positional, parsed.flags);
	return runOne(parsed.positional[0], parsed.flags);
}
