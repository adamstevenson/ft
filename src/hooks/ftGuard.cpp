#include "bashReading.h"
#include "files.h"
#include "hook.h"
#include "process.h"
#include "regex.h"
#include "shellCommand.h"
#include "toolMentions.h"

#include <algorithm>
#include <optional>

namespace {
	using shellCommand::mayMatch;

	// The start of a path a here-doc is written to, which may be quoted or begin with ~ or a variable. &1, 2> and an
	// option are none, and what goes to the terminal or nowhere makes no file.
	const std::string TARGET = R"((?!["']?/dev/(?:null|stdout|stderr|tty)\b)(?![&-]|\d+[<>])["'~$\w./])";

	// What a command that edits is sent to instead: the MCP tools for it that the user left on. '' for none.
	std::string editingTools() {
		return toolMentions::advice("", " ", {"Put the whole change in ONE ft_batch call.", "ft_write creates files.",
			"ft_replace changes a text wherever it stands."});
	}

	std::string wayOfEditing() {
		const std::string tools = editingTools();
		if(tools.empty()) return "Use the file tools of this session, or the ft command line.";
		return "Use the ftmcp MCP tools. " + tools
			+ " In a session without them use the ft command line, with FT_CLI=1 before it.";
	}

	std::string inPlaceRefusal() {
		return "ft-guard: in-place file editing with sed, perl, awk or python is turned off here. " + wayOfEditing()
			+ " If this command was not editing a file, rephrase it so that it does not look like an in-place edit.";
	}

	std::string heredocRefusal() {
		return "ft-guard: writing a file with a shell here-doc redirect (cat or tee into a file) is turned off here. "
			+ wayOfEditing() + " To save what a command prints, redirect the command itself.";
	}

	std::string cliRefusal() {
		return "ft-guard: edits go through the MCP tools here, not through the ft command line. " + wayOfEditing();
	}

	// ft by name, or the one beside this program. Another file named ft is no ft.
	std::string installedFt() {
		return "(?:ft|" + shellCommand::spellingsOf(files::folderOf(process::ownPath()) + "/ft") + ")";
	}

	// The code of a python call, nothing when it cannot be told from the rest of the command: when bash puts a part of
	// it in, which may have been set anywhere, or when the here-doc stands in a text for another program.
	std::optional<std::string> codeInHereDoc(const bashReading& reading, std::size_t offset) {
		const std::optional<hereDoc> read = reading.hereDocAt(offset);
		if(!read || !read->isEnded) return std::nullopt;
		const std::string code(reading.textOf(read->text));
		if(!read->isQuoted && mayMatch(R"(~(?<!\\)(?:\$[\w{(]|`)~)", code)) return std::nullopt;
		return code;
	}

	// The same for the words behind a -c or <<<. Escaped quotes stand around the first one when the call itself is
	// quoted.
	std::optional<std::string> codeInWords(const std::string& command, std::size_t offset) {
		static const std::string WORDS = R"re(~(?:[ \t]++|\\"[^"]*+"|)re" + shellCommand::WORD + ")*+~A";
		static const std::string EXPANDED_IN_FIRST = R"re(~[ \t]*+(?:\\"[^"$`]*+[$`])re"
			R"re(|(?:[^\s"'\\$`]++|'[^']*+'|\$'(?:[^'\\]++|\\.)*+'|"(?:[^"\\$`]++|\\.|\$(?![\w{(]))*+"|\\.)*+)re"
			R"re((?:"(?:[^"\\$`]++|\\.|\$(?![\w{(]))*+)?(?:\$[\w{(]|`))~A)re";
		std::vector<std::string_view> found;
		if(regex::find(EXPANDED_IN_FIRST, command, found, offset) || regex::lastFailed()) return std::nullopt;
		if(!regex::find(WORDS, command, found, offset)) return std::nullopt;
		return std::string(found[0]);
	}

	// Whether the code writes a file: by open() with a mode that writes, which is its second argument or the first one
	// of a path's own open(), or by a function named here.
	bool isWritingCode(const std::string& code) {
		static const std::string MODE = R"re(\s*(?:mode\s*=\s*)?\\?["'][rbt]*[wax+][bt+]*\\?["'])re";
		static const std::string TEXT = R"re([^(),'"]++|'[^',\n]*+'|"[^",\n]*+"|['"])re";
		static const std::string FIRST_ARGUMENT =
			"(?:" + TEXT + R"(|(\((?:)" + TEXT + R"(|,|(?-1))*+\))|,(?!)" + MODE + "))*+";
		static const std::string WRITES = R"re(~(?:\.open\s*\(|\bopen\s*\()re"
			R"re((?!\s*\\?["']/dev/(?:null|stdout|stderr|tty)\b))re" + FIRST_ARGUMENT + ",)" + MODE
			+ R"re(|write_(?:text|bytes)\s*\(|\bos\.(?:remove|unlink|rename|replace)\b|\bshutil\.move\s*\()re"
			+ R"re(|\bPath\([^()]*+\)\.(?:rename|replace|unlink)\s*\()re"
			+ R"re(|\bfileinput\b[\s\S]*?\binplace\s*=\s*(?:True|1)\b~)re";
		return mayMatch(WRITES, code);
	}

	// Whether a python gets code with -c, in a here-string or as a here-doc that writes a file. A python that gets its
	// code in another way is not looked into.
	bool isPythonWriter(const std::string& command) {
		static const std::string CALL = R"(\bpython(?:[23](?:\.\d+)?)?\b(?:[^|;&\n]|(?<=[<>])&)*)";
		static const std::string GIVEN_CODE = "~" + CALL + R"(?(?:(?P<inWords>\s-[bBdEiIOPqsSuvVx]*c|<<<)|(?=<<))|)"
			+ CALL + "+(*SKIP)(*F)~";
		const bashReading reading(command);
		std::size_t from = 0;
		while(const std::optional<regex::match> call = regex::first(GIVEN_CODE, command, from)) {
			from = call->end();
			std::optional<std::string> code;
			if(call->named("inWords").empty()) {
				code = codeInHereDoc(reading, from);
			} else {
				code = codeInWords(command, from);
			}
			// The whole command holds the code of every other call as well.
			if(!code) return isWritingCode(command);
			if(isWritingCode(*code)) return true;
		}
		return regex::lastFailed() && isWritingCode(command);
	}

	// A program that edits in place when an option says so. The patterns hold at one place: what may stand between its
	// name and that option, and the option.
	struct inPlaceEditor {
		std::string name;
		Strings between;
		std::string option;

		inPlaceEditor(const std::string& name, const Strings& words, const std::string& option)
			: name(R"(~\b)" + name + R"(['"]?(?=[ \t])~)"), option("~[ \\t]++['\"]?" + option + "~A") {
			for(const std::string& word : words) between.push_back("~[ \\t]++" + word + "~A");
		}
	};

	// Letters that take a value end a group of options, so only those that take none may stand before the i. sed takes
	// options anywhere, and perl before its script, whose own come after it.
	const std::vector<inPlaceEditor>& inPlaceEditors() {
		using shellCommand::WORD;
		static const std::vector<inPlaceEditor> EDITORS = {
			{"g?sed", {WORD}, "-(?:-i|[nErsuzb]*i)"},
			{"perl", {"['\"]?-(?:I|[a-zA-Z0-9]*[eE])['\"]?[ \\t]+" + WORD, "(?=['\"]?-[^\\s'\"])" + WORD},
				"-[acnpswlStTuUvWX0-9]*i"},
			{"g?awk", {WORD}, "(?:-i|--include)[ \\t='\"]*inplace"},
		};
		return EDITORS;
	}

	// Looks for the option of an editor behind each of its names in a command. A place reached once is not walked from
	// again: a long list of words that holds the name many times would else take hours.
	class optionSearch {
	public:
		optionSearch(const inPlaceEditor& editor, const std::string& command)
			: editor(editor), command(command), wasReached(command.size() + 1) {}

		bool isFound() {
			bool found = false;
			regex::eachSpan(editor.name, command, [&](std::size_t, std::size_t end) {
				found = isFoundFrom(end);
				return !found;
			});
			return found;
		}

	private:
		const inPlaceEditor& editor;
		const std::string& command;
		std::vector<bool> wasReached;
		std::vector<std::string_view> found;

		bool isFoundFrom(std::size_t start) {
			std::vector<std::size_t> places = {start};
			while(!places.empty()) {
				const std::size_t place = places.back();
				places.pop_back();
				if(wasReached[place]) continue;
				wasReached[place] = true;
				if(regex::find(editor.option, command, found, place) || regex::lastFailed()) return true;
				for(const std::string& word : editor.between) {
					if(regex::find(word, command, found, place)) places.push_back(place + found[0].size());
					if(regex::lastFailed()) return true;
				}
			}
			return false;
		}
	};

	bool isInPlaceEdit(const std::string& command) {
		const auto edits = [&](const inPlaceEditor& editor) { return optionSearch(editor, command).isFound(); };
		return std::ranges::any_of(inPlaceEditors(), edits) || isPythonWriter(command);
	}

	// FT_CLI=1 is the way in for a session without the MCP tools. With those for editing turned off there is nothing to
	// send the caller to.
	bool isCliEdit(const std::string& command) {
		if(text::contains(command, "FT_CLI=1") || editingTools().empty()) return false;
		return mayMatch(R"(~(?:^|[;&|(]\s*|\s)ft\s+(?:batch|write|replace|rereplace|setlines)\b)"
			R"((?!\s+(?:--help|-h)(?:[\s|;&)]|\z))~)", command);
	}

	// cat or tee, the here-doc and the redirect in one pipeline. A command that saves its output is left alone. A > in
	// quotes redirects nothing, unless the quoted text is a command for sh -c.
	bool isHeredocToFile(const std::string& pipeline) {
		static const std::string TEE = R"(~\btee(?:\s+-\S+)*\s+)" + TARGET + R"(|\btee(?:\s+-\S+)*+(*SKIP)(*F)~)";
		static const std::string REDIRECT = R"(~(?:^|\s|\bcat|<<-?\s*['"\\]?[\w-]+['"]?)[1&]?>>?\|?\s*)" + TARGET
			+ R"re(|(?:\s-[a-z]*c\s+['"]|\\.|'[^']*+'|"(?:[^"\\]++|\\.)*+")(*SKIP)(*F)~)re";
		if(!mayMatch(R"(~<<-?\s*['"\\]?[A-Za-z_]~)", pipeline)) return false;
		return mayMatch(TEE, pipeline) || (mayMatch(R"(~\bcat\b~)", pipeline) && mayMatch(REDIRECT, pipeline));
	}

	std::string refusalOf(const std::string& given) {
		const std::string readable = shellCommand::withPlainShellTexts(given);
		const std::string local = shellCommand::withoutRemoteWork(shellCommand::withoutComments(
			shellCommand::withoutPayloads(shellCommand::withoutShownNames(readable), installedFt())));
		if(isInPlaceEdit(shellCommand::withoutLineJoins(shellCommand::withoutSearches(local)))) return inPlaceRefusal();
		if(isCliEdit(shellCommand::withoutLineJoins(local))) return cliRefusal();
		const std::string command = shellCommand::withoutLineJoins(shellCommand::withoutProgramInput(local));
		if(std::ranges::any_of(regex::split(R"(~\n|;|&&|\|\|~)", command), isHeredocToFile)) return heredocRefusal();
		return "";
	}

	class ftGuard : public hook {
	public:
		std::string name() const override { return "ftGuard"; }
		std::string purpose() const override { return "refuses a Bash command that edits or writes a file past ft"; }
		hookPlace place() const override { return {.event = "PreToolUse", .matcher = "Bash"}; }

		void answer(const hookCall& call) const override {
			const std::string reason = refusalOf(call.shellCommand());
			if(!reason.empty()) hookCall::deny(reason);
		}
	};
}

std::unique_ptr<hook> hookKinds::ftGuard() {
	return std::make_unique<class ftGuard>();
}
