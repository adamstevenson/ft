#include "argParser.h"
#include "commands.h"
#include "editGuards.h"
#include "editOptions.h"
#include "escapedMarkup.h"
#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "givenPath.h"
#include "leadingMark.h"
#include "legacyCharset.h"
#include "lineBreaks.h"
#include "lineEndings.h"
#include "linkChain.h"
#include "newFileMode.h"
#include "pathKind.h"
#include "process.h"
#include "replacementFile.h"
#include "shownPath.h"
#include "streamWriter.h"
#include "toolMentions.h"
#include "wording.h"

#include <cerrno>
#include <unordered_map>

namespace {
	constexpr mode_t NEW_FILE_MODE = 0666;
	constexpr mode_t NEW_FOLDER_MODE = 0755;

	class writeCommand : public ftCommand {
	public:
		std::string name() const override { return "write"; }
		std::string summary() const override { return "create a file (or rewrite one whole) from stdin"; }
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// Renaming over a link would replace the link itself and orphan its target.
	std::string withoutLink(const std::string& path) {
		if(path.empty()) fail("the file name is empty; nothing was written");
		const std::string target = linkChain::followed(path);
		if(target.empty()) fail(shownPath::of(path) + " " + linkChain::of(path).deadEndText() + "; nothing was written");
		return target;
	}

	// A created file ends with a newline unless --no-final-newline asks for one without.
	std::string contentFromInput(const flagValues& flags) {
		std::string content = console::input();
		if(content.empty() && flags.has("--allow-empty")) return content;
		if(content.empty()) fail("no content on stdin — pipe or heredoc the file body");
		if(!flags.has("--no-final-newline") && content.back() != '\n') {
			content += lineEndings::at(content, content.size(), "\n");
		}
		return content;
	}

	// Whether a file is at the path; refused when the write may not take its place.
	bool hasReplaceable(const std::string& path, const flagValues& flags) {
		const std::optional<struct stat> status = files::status(path);
		if(!status) {
			givenPath::requireCreatable(path);
			return false;
		}
		if(!pathKind::isFile(*status)) {
			fail(shownPath::of(path) + " is " + pathKind::phrase(*status) + ", not a file; nothing was written");
		}
		// An empty file (one ft tmp just made, or a touch) holds nothing a write could lose.
		if(status->st_size > 0 && !flags.has("--force")) {
			fail(path + " already exists — writing would replace all of it.\n"
				"  pass --force to rewrite it whole" + toolMentions::advice(", or use ft batch to change part of it"));
		}
		editGuards::requireWritable(path);
		return true;
	}

	void requireFolder(const std::string& folder, const flagValues& flags) {
		if(files::isFolder(folder) || flags.has("--parents")) return;
		fail("no such directory: " + folder + "\n  pass --parents to create it");
	}

	void create(const std::string& path, const std::string& content, const flagValues& flags) {
		const std::string folder = files::folderOf(path);
		if(!files::isFolder(folder) && !files::makeFolder(folder, NEW_FOLDER_MODE, true)) {
			fail("cannot create directory: " + folder + ": " + files::lastProblem());
		}
		replacementFile file(path, standingFile::refused);
		if(file.path().empty()) fail("cannot create a temp file next to " + path + ": " + files::lastProblem());
		if(!file.append(content)) fail("cannot write: " + path + ": " + files::lastProblem());
		if(file.install(newFileMode::allowed(NEW_FILE_MODE))) return;
		if(errno == EEXIST) {
			hasReplaceable(path, flags);
			fail(path + " was made by another program meanwhile; nothing was written");
		}
		fail("cannot create: " + path + ": " + files::lastProblem());
	}

	std::string oldContent(const std::string& path) {
		std::optional<std::string> content = files::read(path);
		if(!content) fail("cannot read: " + path + ": " + files::lastProblem() + "; nothing was written");
		return std::move(*content);
	}

	// Whether new content is to end its lines in \r\n, as most of the old do. Content that holds a \r\n has endings of its
	// own.
	bool takesCrlf(const std::string& before, const std::string& content) {
		const lineBreaks old = lineBreaks::in(before);
		return old.crlf() > old.lf() && !text::contains(content, "\r\n");
	}

	// What goes into the file, and how it came to differ from what was sent.
	struct fittedContent {
		std::string text;
		bool isUnescaped = false;
		bool keepsCrlf = false;
		bool keepsMark = false;
		// Of the file, when the text sent had to be put in it.
		std::string charset;
	};

	// The content sent, in the line endings and the charset of what the file held before, and after its byte order
	// mark: whoever rewrites the file did not see any of them. Behind that mark a #! would start no program.
	fittedContent fitted(const std::string& sent, const std::string& before, const std::string& path,
		const flagValues& flags) {
		fittedContent content;
		content.text = sent;
		std::optional<std::string> unescaped;
		if(!flags.has("--allow-invalid")) unescaped = escapedMarkup::decoded(sent);
		content.isUnescaped = unescaped.has_value();
		if(unescaped) content.text = *unescaped;
		content.keepsCrlf = takesCrlf(before, content.text);
		if(content.keepsCrlf) content.text = lineEndings::withEnding(content.text, "\r\n");
		if(legacyCharset::changes(content.text)) content.charset = legacyCharset::keptBy(before);
		if(!content.charset.empty()) content.text = legacyCharset::fromUtf8(content.text, content.charset, path);
		content.keepsMark = leadingMark::lengthIn(before) > 0 && leadingMark::lengthIn(content.text) == 0
			&& !text::startsWith(content.text, "#!");
		if(content.keepsMark) content.text.insert(0, encoding::BYTE_ORDER_MARK);
		return content;
	}

	// How many of the new lines the old ones had, in any order. Each old line counts once, so a repeated line is not
	// matched twice.
	std::size_t countKept(const Strings& before, const Strings& after) {
		std::unordered_map<std::string, long long> unmatched;
		for(const std::string& line : before) unmatched[line]++;
		std::size_t kept = 0;
		for(const std::string& line : after) {
			const auto found = unmatched.find(line);
			if(found == unmatched.end() || found->second == 0) continue;
			found->second--;
			kept++;
		}
		return kept;
	}

	// Lines that only changed places are nothing ft batch would have made shorter, so there is no note on them.
	void noteLinesTakenOut(std::size_t before, std::size_t after) {
		if(before == after) return;
		ftReport::note(toolMentions::advice("this only took out " + std::to_string(before - after) + " of the "
			+ std::to_string(before) + " lines the file had. ft batch deletes lines without sending the rest."));
	}

	// A whole-file rewrite that kept most of the lines was an edit in disguise: say how many it kept, so the next
	// change to an existing file goes through ft batch. Nothing to say when most lines changed.
	void noteKeptLines(const std::string& before, const std::string& after) {
		if(before == after) {
			ftReport::note("the content is the same as before");
			return;
		}
		const Strings oldLines = text::split("\n", text::trimRight(before, "\n"));
		const Strings lines = text::split("\n", text::trimRight(after, "\n"));
		const std::size_t total = lines.size();
		const std::size_t kept = countKept(oldLines, lines);
		if(kept == total) {
			noteLinesTakenOut(oldLines.size(), total);
			return;
		}
		if(kept * 2 < total) return;
		ftReport::note(toolMentions::advice(std::to_string(kept) + " of these " + std::to_string(total)
			+ " lines were already in the file. ft batch on the " + std::to_string(total - kept)
			+ " that changed keeps the rest byte for byte and costs a fraction of a rewrite."));
	}

	// replacing is what taking the old file's place changed beside the content.
	void addNotes(const fittedContent& content, const std::string& before, const std::string& replacing) {
		if(content.isUnescaped) {
			ftReport::note("the content came with every < and > as &lt; and &gt;, and was written with the signs "
				"themselves; --allow-invalid writes it as given");
		}
		if(!content.text.empty() && content.text.back() != '\n') {
			ftReport::note("no_final_newline=true: the file has no newline after its last line; if it should end with "
				"one, write it again without that");
		}
		if(!replacing.empty()) ftReport::note(replacing);
		if(!before.empty()) noteKeptLines(before, content.text);
		if(content.keepsCrlf) {
			ftReport::note("the lines end in CRLF, as they did before"
				+ toolMentions::advice("; ft_encoding to_lf=true gives them LF"));
		}
		if(!content.charset.empty()) ftReport::note(legacyCharset::keptNote(content.charset));
		if(content.keepsMark) {
			ftReport::note("the file starts with a byte order mark, as it did before"
				+ toolMentions::advice("; ft_replace regex=true takes ^\\x{FEFF} out"));
		}
	}
}

commands::Made commands::write() {
	return std::make_unique<writeCommand>();
}

std::string writeCommand::helpText() const {
	return "usage: ft write [flags] <file>          ALL flags come before the file\n"
		"\n"
		"Writes the file from stdin — the whole content, not an edit.\n\n"
		"  ft write src/newThing.php <<'EOF'\n"
		"  <?php\n"
		"  class newThing {\n"
		"  }\n"
		"  EOF\n\n"
		"RULES:\n"
		"  1. An existing file is NEVER overwritten without --force, because\n"
		"     creating and rewriting are different intents; an EMPTY one is\n"
		"     filled without it, since there is nothing to lose.\n"
		"  2. A missing parent directory is an error unless --parents.\n"
		"  3. The content is syntax-checked before it is written, exactly as\n"
		"     for an edit; --allow-invalid overrides.\n"
		"  4. Rewriting a file whose lines mostly end in CRLF keeps CRLF, unless\n"
		"     the content has CRLF of its own and so is written as it is.\n"
		"  5. Content that does not end with a newline gets one, unless\n"
		"     --no-final-newline, for a file that must end without it.\n"
		"  6. No content is an error unless --allow-empty, which makes an empty\n"
		"     file and never empties one.\n"
		"For changing PART of a file use ft batch — it is anchored and atomic.\n\n"
		+ argParser::optionsHelp(spec());
}

Json writeCommand::spec() const {
	return Json::object({
		{"tool", "write"},
		{"records", true},
		{"input", nullptr},
		{"data", "path, lines"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/new.txt"})},
			{"stdin", "hello\n"}, {"expect", "result"}})})},
		{"description", "Create a NEW file, syntax-checked before it is written. "
			+ toolMentions::advice("To change part of an existing file use ft_batch; ") + "force=true rewrites one whole."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true},
				{"required", true}, {"terse", true},
				{"description", "The file to create"}})},
			{"content", Json::object({{"type", "string"}, {"cli", "stdin"}, {"flag", "--allow-empty"}, {"required", true},
				{"description", "The whole content"}})},
			{"force", editOptions::flag("--force", "Rewrite an existing file whole")},
			{"parents", Json::object({{"type", "boolean"}, {"cli", "--parents"}, {"terse", true},
				{"description", "Create missing parent directories"}})},
			// Measured: as raw, "bytes exactly", it was set for ordinary files, which then lacked their last newline.
			{"no_final_newline", editOptions::flag("--no-final-newline", "The file must end without one")},
			{"allow_invalid", editOptions::flag("--allow-invalid", "Write even if the content does not parse")},
		})},
	});
}

int writeCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	if(parsed.positional.size() != 1) fail("usage: ft write [flags] <file>");
	const std::string path = withoutLink(parsed.positional[0]);
	hasReplaceable(path, flags);
	requireFolder(files::folderOf(path), flags);
	const std::string sent = contentFromInput(flags);
	// The content may take its time to arrive, and a file made or filled meanwhile must not be lost.
	const fileVersion found = fileVersion::of(path);
	const bool isThere = hasReplaceable(path, flags);
	std::string before;
	if(isThere) before = oldContent(path);
	if(sent.empty() && !before.empty()) fail("content is empty, and " + path + " is not; nothing was written");
	const fittedContent content = fitted(sent, before, path, flags);
	editGuards::requireParses(path, content.text, "content", flags);
	std::string replacing;
	if(isThere) {
		replacing = streamWriter::rewrite(path, content.text, found);
	} else {
		create(path, content.text, flags);
	}

	std::string verb = "created";
	if(isThere) verb = "rewrote";
	if(isThere && before.empty()) verb = "filled the empty file with";
	const std::string lines = std::to_string(textLines::countIn(content.text));
	ftReport::verdict(path + ": " + verb + " " + lines + " line(s); the file is current as written, "
		"no need to read it back");
	ftReport::row("", shownPath::onOneLine(path) + "\t" + lines + "\n");
	ftReport::file(path);
	addNotes(content, before, replacing);
	return FT_OK;
}
