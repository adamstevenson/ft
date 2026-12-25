#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "fileComparison.h"
#include "files.h"
#include "folderComparison.h"
#include "ftReport.h"
#include "gitQuery.h"
#include "process.h"
#include "regex.h"
#include "wording.h"

#include <algorithm>

namespace {
	const std::string USAGE = "usage: ft diff [--limit <n>] <file> <against>; ft diff --stdin <file>; "
		"ft diff --git [--ref <ref>] <file>";
	// What git show says of a path the ref does not hold.
	const std::string NOT_IN_REF = "~exists on disk, but not in|does not exist in~";

	fileComparison::view viewFrom(const flagValues& flags) {
		if(!flags.has("--limit")) return {};
		return {std::max(0LL, flags.integer("--limit")), true};
	}

	int againstGit(const std::string& file, const std::string& ref, const fileComparison::view& view) {
		const diffSide current = diffSide::ofFile(file);
		// git would take it for an option, and one of show's writes a file.
		if(text::startsWith(ref, "-")) fail("--ref takes a commit, branch or tag, not " + ref);
		const std::string resolved = files::resolved(file).value_or(file);
		const process::result stored = gitQuery::in(files::folderOf(resolved),
			{"show", ref + ":./" + files::nameOf(resolved)});
		if(!stored.started) fail("could not start git: " + files::lastProblem());
		if(stored.exit == 0) {
			return fileComparison::emit(diffSide::ofText(current.label() + " at " + ref, stored.output), current, view);
		}
		const std::string errors = text::trim(stored.errors);
		if(text::contains(errors, "not a git repository")) fail(current.label() + " is not in a git repository");
		if(!regex::matches(NOT_IN_REF, errors)) fail("git show " + ref + ": " + errors);
		const std::string lines = quantity::of(textLines::countIn(current.content()), "line", "lines");
		return ftReport::noResult(current.label() + " is not in " + ref + ": git has no version of it there ("
			+ lines + " on disk)");
	}

	int compared(const std::string& left, const std::string& right, const fileComparison::view& view) {
		for(const std::string& path : {left, right}) {
			if(!files::exists(path)) fail("no file or folder " + path);
		}
		const bool isLeftFolder = files::isFolder(left);
		if(isLeftFolder != files::isFolder(right)) fail("ft diff compares a file with a file, or a folder with a folder");
		if(isLeftFolder) return folderComparison::emit(left, right);
		return fileComparison::emit(diffSide::ofFile(left), diffSide::ofFile(right), view);
	}

	class diffCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::diff() {
	return std::make_unique<diffCommand>();
}

std::string diffCommand::name() const {
	return "diff";
}

std::string diffCommand::summary() const {
	return "compare two files or folders: how they differ first, then the diff, clipped";
}

std::string diffCommand::helpText() const {
	return USAGE + "\n\n"
		"Files: one sentence (differ in N places, +added -removed lines), then the unified diff,\n"
		"clipped to --limit lines. When the text is the same but the bytes are not, it names why:\n"
		"line endings, trailing whitespace, final newline, BOM, tabs vs spaces. Two JSON, YAML, .ini or .env files:\n"
		"the changed leaves first, left value -> right value, then those only in one file, by its name;\n"
		"a text diff that is mostly formatting is left out unless --limit is\n"
		"given. Quotes around a value change nothing, save where they change its meaning: a $ or a\n"
		"backtick that single quotes keep in .env, ${NAME} in .ini, \\n in a .env file's double quotes,\n"
		"and a quoted null in YAML, where ~, null and an empty value are one. Booleans compare by\n"
		"meaning: YAML's true/false, yes/no and on/off in lower, Capitalized or UPPER case (YAML 1.1); an INI file's\n"
		"unquoted on/yes/true and off/no/false/none in any case, as PHP reads them (quoted, they are\n"
		"text). Folders: the files\n"
		"only in one, the files that differ with their line counts, modes, symlink targets (read, never\n"
		"followed) and types (file, symlink, folder) that changed, and how many are identical.\n"
		"--stdin compares the file with stdin; --git with its version at HEAD, or at --ref. Give one of them.\n"
		"Exit 2 when they are identical.\n\n"
		+ argParser::optionsHelp(spec());
}

Json diffCommand::spec() const {
	return Json::object({
		{"tool", "diff"},
		{"input", "stdin"},
		{"data", "diff line; folders: path, state, added, removed"},
		{"examples", Json::list({
			Json::object({{"args", Strings{"{dir}/notes.txt", "{dir}/other.txt"}}, {"expect", "result"}}),
			Json::object({{"args", Strings{"{dir}/notes.txt", "{dir}/notes.txt"}}, {"expect", "noResult"}}),
		})},
		{"description", "Compare two files or folders (diff -u), the answer first, "
			"then the diff; differences you cannot see are named (CRLF, whitespace, BOM). JSON and .ini by changed leaf. "
			"Folders: only-in, differing files, mode and link changes. git=true diffs against HEAD."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"required", true},
				{"description", "A file or folder"}})},
			{"against", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"terse", true},
				{"description", "File or folder to compare with"}})},
			{"stdin", Json::object({{"type", "string"}, {"cli", "stdin"}, {"flag", "--stdin"},
				{"description", "Text to compare file with"}})},
			{"git", Json::object({{"type", "boolean"}, {"cli", "--git"}, {"description", "Compare file with HEAD's"}})},
			{"ref", Json::object({{"type", "string"}, {"cli", "--ref"}, {"placeholder", "ref"},
				{"description", "A ref in place of HEAD"}})},
			{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"},
				{"description", "Diff lines shown (default 200)"}})},
		})},
		{"synonyms", Json::object({{"a", "file"}, {"b", "against"}})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int diffCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	const Strings& given = parsed.positional;
	const fileComparison::view view = viewFrom(flags);
	const bool isAgainstGit = flags.has("--git") || flags.has("--ref");
	const bool isAgainstInput = flags.has("--stdin");
	if(isAgainstGit && isAgainstInput) {
		fail("give --stdin or --git/--ref, not both: a file is compared with one other text");
	}
	std::size_t expected = 2;
	if(isAgainstGit || isAgainstInput) expected = 1;
	if(given.size() != expected) fail(USAGE + ": give against, stdin or git");
	if(isAgainstGit) return againstGit(given[0], flags.text("--ref", "HEAD"), view);
	if(!isAgainstInput) return compared(given[0], given[1], view);
	const diffSide piped = diffSide::ofText("stdin", console::input());
	return fileComparison::emit(diffSide::ofFile(given[0]), piped, view);
}
