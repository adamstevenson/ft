#pragma once
#include <string>

// A command line of Bash as the guards read it. What a function here takes out of a command is what bashReading is sure
// of; the rest stays, and is judged.
namespace shellCommand {
	// A pattern of any word of a command. A quoted text is one word, even one that holds a line break, a | or a -i, and
	// so is a $(...), <(...) or `...`. The ) or ` that closes what the word stands in is no part of it. The pattern has
	// one group.
	inline const std::string WORD =
		R"re((?:[^\s|;&'"\\()<>$`]++|\\.|'[^']*+'|"(?:[^"\\]++|\\.)*+"|\$'(?:[^'\\]++|\\.)*+')re"
		R"re(|[<>$]|(?<=[<>])&|&(?=>)|(\((?:[^()'"\\]++|\\.|'[^']*+'|"(?:[^"\\]++|\\.)*+"|(?-1))*+\))|\()re"
		R"re(|`(?=[^\s;|&)`'"])(?:[^`\\]++|\\.)*+`)++)re";

	// A pattern of a program named by its whole path, which may be written from ~.
	std::string spellingsOf(const std::string& program);

	// A command goes on over a line that ends in a backslash. The others here take the command as given, before that:
	// bash joins no lines in a quoted here-doc.
	std::string withoutLineJoins(const std::string& command);
	// The command less the names in quotes that echo or printf shows, as in echo 'sed' -i, when no shell may run them.
	std::string withoutShownNames(const std::string& command);
	// The command with each bash -c "..." whose only escapes stand for the letter behind them, as in \", written as
	// bash -c '...', which is the same to bash and can be read.
	std::string withPlainShellTexts(const std::string& command);
	std::string withoutComments(const std::string& command);
	// The command less the quoted here-docs that are data for the program that reads them: the message of a git commit,
	// and what ft writes. The pattern is that of ft.
	std::string withoutPayloads(const std::string& command, const std::string& ft);
	// The command less what runs on another machine: each call of ssh, and of the relay that the user's settings name,
	// is cut down to the program, and the here-docs it is handed go. A command in $(...) or `...` among them runs on
	// this machine, so it stays.
	std::string withoutRemoteWork(const std::string& command);
	// The command with each call of grep, rg, ugrep, git grep and git log cut down to the program: what they look for
	// is no command.
	std::string withoutSearches(const std::string& command);
	// The command less the << of each here-doc that is the code or the input of a program which hands on none of it, such
	// as python or psql: what comes out of that is no here-doc any more. Programs nobody listed keep theirs.
	std::string withoutProgramInput(const std::string& command);

	// Whether the pattern matches, or PCRE gave up on it: a guard does not wave through what it could not read.
	bool mayMatch(const std::string& pattern, const std::string& command);
}
