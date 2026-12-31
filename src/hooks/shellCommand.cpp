#include "shellCommand.h"

#include "bashReading.h"
#include "files.h"
#include "hookSettings.h"
#include "process.h"
#include "regex.h"

#include <algorithm>

namespace {
	// Programs that hand on what they read and run nothing of it.
	const Strings PASSING = {"cat", "sed", "envsubst", "tr", "base64", "gzip"};

	// Programs that print what they work out from their input and not that input itself, when the words behind them, a
	// line each and less their quotes, match. Both are patterns.
	struct inputReader {
		std::string program;
		std::string words;
	};

	const std::vector<inputReader>& inputReaders() {
		// The here-doc is the code only when no script, code or module is named, as in run.py, perl -pe 1 and python -m
		// json.tool: those get it as data. A variable may hold one of them. What follows a - is for the code.
		static const std::string READS_CODE = R"(~\A(?:-d\n[^\n$`]*=[^\n$`]*\n)"
			R"(|(?!-[a-zA-Z0-9]*[cefmnprBEFR]|--(?:eval|print|run|process))-[^\n$`]+\n)*+(?:-\n.*)?\z~s)";
		static const std::vector<inputReader> READERS = {
			{R"(~^(?:python(?:[23](?:\.\d+)?)?|php[\d.]*|node|ruby|perl|lua|Rscript)\z~)", READS_CODE},
			{R"(~^(?:psql|mysql|mariadb|sqlite3|duckdb|mongosh|sqlplus|sqlcmd)\z~)", "~~"},
			{R"(~^curl\z~)", R"(~\A(?!.*file:)~si)"},
		};
		return READERS;
	}

	// Pieces to leave out of a command.
	class cutting {
	public:
		explicit cutting(const bashReading& reading) : reading(reading) {}

		void cut(textSpan piece) {
			if(piece.start < piece.end) pieces.push_back(piece);
		}

		// The spans that stay are in order.
		void cutAround(textSpan piece, const std::vector<textSpan>& staying) {
			std::size_t from = piece.start;
			for(const textSpan& kept : staying) {
				if(kept.start < from) continue;
				cut({.start = from, .end = kept.start});
				from = kept.end;
			}
			cut({.start = from, .end = piece.end});
		}

		// The arguments of a call behind one of its words.
		void cutBehind(const shellCall& call, std::size_t word, const std::vector<textSpan>& staying) {
			cutAround({.start = call.words[word].end, .end = call.range.end}, staying);
		}

		// The << as well, so that what is left reads as it did. A command that bash runs in the text stays, with a line
		// break behind it.
		void cutHereDoc(const hereDoc& read) {
			if(!read.isEnded || !read.isReadable) return;
			cut(read.opener);
			std::size_t end = read.next;
			if(!read.runs.empty()) end = std::max(read.text.end, read.next - 1);
			cutAround({.start = read.text.start, .end = end}, read.runs);
		}

		std::string rest(const std::string& command) {
			std::ranges::sort(pieces, {}, &textSpan::start);
			std::string kept;
			std::size_t from = 0;
			for(const textSpan& piece : pieces) {
				if(piece.start > from) kept += command.substr(from, piece.start - from);
				from = std::max(from, piece.end);
			}
			return kept + command.substr(from);
		}

		const bashReading& reading;

	private:
		std::vector<textSpan> pieces;
	};

	// The index of the subcommand of a git call, the number of its words when there is none.
	std::size_t subcommandIndex(const bashReading& reading, const shellCall& call, std::size_t git) {
		std::size_t index = git + 1;
		while(index < call.words.size()) {
			const std::string_view word = reading.wordOf(call, index);
			if(word == "-C" || word == "-c") {
				index += 2;
			} else if(word == "--no-pager") {
				index++;
			} else {
				return index;
			}
		}
		return call.words.size();
	}

	bool isCommit(const bashReading& reading, const shellCall& call) {
		if(!call.isWhole || reading.programOf(call) != "git") return false;
		return reading.wordOf(call, subcommandIndex(reading, call, call.program)) == "commit";
	}

	// Whether the word there is the value of -m or --message, behind the word commit.
	bool isMessage(const bashReading& reading, const shellCall& commit, std::size_t index) {
		if(index <= subcommandIndex(reading, commit, commit.program) || index >= commit.words.size()) return false;
		if(regex::matches("~^(?:-m|--message=)~", reading.wordOf(commit, index))) return true;
		return regex::matches("~^(?:-[a-z]*m|--message)\\z~", reading.wordOf(commit, index - 1));
	}

	// Whether it reads the message from stdin.
	bool isCommitOfInput(const bashReading& reading, const shellCall& call) {
		if(!isCommit(reading, call)) return false;
		const std::size_t count = call.words.size();
		for(std::size_t index = 0; index < count; index++) {
			const std::string word(reading.wordOf(call, index));
			if(regex::matches("~^(?:-[a-z]*F|--file=)-\\z~", word)) return true;
			const bool isNamedNext = regex::matches("~^(?:-[a-z]*F|--file)\\z~", word);
			if(isNamedNext && reading.wordOf(call, index + 1) == "-") return true;
		}
		return false;
	}

	// The cat of git commit -m "$(cat <<'EOF' ...)", which only prints the message.
	bool isCatForCommit(const bashReading& reading, const shellCall& call) {
		const bool isAlone = call.isWhole && !call.previous && !call.next && !call.isWritingFile;
		if(!isAlone || !call.outer || call.words.size() != 1 || reading.wordOf(call, 0) != "cat") return false;
		const shellCall& outer = reading.calls()[*call.outer];
		return isCommit(reading, outer) && isMessage(reading, outer, reading.wordAt(outer, call.range.start));
	}

	// Whether it is ft that takes its payload from stdin, with no variable set for it but FT_CLI.
	bool isFtPayload(const bashReading& reading, const shellCall& call, const std::string& ft) {
		for(std::size_t index = 0; index < call.program; index++) {
			const std::string_view word = reading.wordOf(call, index);
			if(word != "FT_CLI=1" && !bashScanner::isReserved(word)) return false;
		}
		return call.isWhole && regex::matches("~^" + ft + "\\z~", reading.programWordOf(call))
			&& text::isOneOf(reading.wordOf(call, call.program + 1), {"batch", "write", "setlines", "grep"});
	}

	// A pattern of ssh and of the relay, as a call names them.
	std::string remotePrograms() {
		std::string programs = "(?:[^\"'`]*/)?ssh";
		const std::string relay = hookSettings::relay();
		if(!relay.empty()) programs += "|" + shellCommand::spellingsOf(relay);
		return "~^(?:" + programs + ")\\z~";
	}

	bool isPassing(const bashReading& reading, const shellCall& call) {
		return call.isWhole && !call.isWritingFile && text::isOneOf(reading.programOf(call), PASSING);
	}

	void cutHereDocs(cutting& cuts, const shellCall& call) {
		for(const std::size_t index : call.hereDocs) cuts.cutHereDoc(cuts.reading.hereDocs()[index]);
	}

	// What the programs before it in the pipeline hand on is for the other machine too, as in cat <<'EOF' | ssh h sh.
	void cutRemoteInput(cutting& cuts, const shellCall& call) {
		cutHereDocs(cuts, call);
		std::optional<std::size_t> before = call.previous;
		while(before && isPassing(cuts.reading, cuts.reading.calls()[*before])) {
			cutHereDocs(cuts, cuts.reading.calls()[*before]);
			before = cuts.reading.calls()[*before].previous;
		}
	}

	// Whether it reads its input and prints nothing of it. xargs keeps the input for itself.
	bool isKeepingInput(const bashReading& reading, const shellCall& call) {
		const std::string program = reading.programOf(call);
		const auto known = std::ranges::find_if(inputReaders(),
			[&](const inputReader& reader) { return regex::matches(reader.program, program); });
		if(!call.isWhole || known == inputReaders().end()) return false;
		const Strings words = reading.valuesOf(call);
		const auto behindProgram = words.begin() + static_cast<std::ptrdiff_t>(call.program) + 1;
		const bool isBehindXargs = std::any_of(words.begin(), behindProgram,
			[](const std::string& word) { return files::nameOf(word) == "xargs"; });
		if(isBehindXargs) return false;
		std::string lines;
		std::for_each(behindProgram, words.end(), [&](const std::string& word) { lines += word + "\n"; });
		return regex::matches(known->words, lines);
	}

	void cutOpeners(cutting& cuts, const shellCall& call) {
		for(const std::size_t index : call.hereDocs) {
			const hereDoc& read = cuts.reading.hereDocs()[index];
			if(read.isEnded) cuts.cut(read.opener);
		}
	}

	// The text of a word in double quotes as a shell gets it, when it has escapes, nothing in it is expanded and '...' can
	// hold it.
	std::optional<std::string> escapedText(std::string_view word) {
		if(!text::contains(word, "\\")) return std::nullopt;
		if(!regex::matches(R"(~^"(?:[^"\\$`']++|\\[^\n'])*+"\z~)", word)) return std::nullopt;
		std::string text;
		const std::size_t end = word.size() - 1;
		for(std::size_t index = 1; index < end; index++) {
			const bool isEscape = word[index] == '\\' && regex::matches(R"(~^["\\$`]~)", word.substr(index + 1, 1));
			if(isEscape) index++;
			text += word[index];
		}
		return text;
	}

	// The index of the last word that names a search, the number of the words for a call that is none.
	std::size_t searchIndex(const bashReading& reading, const shellCall& call) {
		static const std::string SEARCH = "~^(?:(?:[bx]?z)?[efu]?grep|rg|ug)\\z~";
		const std::string name = reading.programOf(call);
		if(regex::matches(SEARCH, name)) return call.program;
		if(name != "git") return call.words.size();
		const std::size_t subcommand = subcommandIndex(reading, call, call.program);
		if(text::isOneOf(reading.wordOf(call, subcommand), {"grep", "log"})) return subcommand;
		return call.words.size();
	}

	// The here-docs of a search stay whole, as what is left is read again.
	std::vector<textSpan> stayingIn(const bashReading& reading, const shellCall& call) {
		std::vector<textSpan> staying = call.runs;
		for(const std::size_t index : call.hereDocs) staying.push_back(reading.hereDocs()[index].opener);
		std::ranges::sort(staying, {}, &textSpan::start);
		return staying;
	}
}

std::string shellCommand::spellingsOf(const std::string& program) {
	std::string spellings = "(?:" + regex::quoted(program);
	const std::string home = process::environmentValue("HOME");
	if(!home.empty() && text::startsWith(program, home + "/")) {
		spellings += "|\\~" + regex::quoted(program.substr(home.size()));
	}
	return spellings + ")";
}

std::string shellCommand::withoutLineJoins(const std::string& command) {
	return regex::replace(R"(~(?<!\\)(?:\\\\)*\K\\\n~)", "", command);
}

std::string shellCommand::withoutShownNames(const std::string& command) {
	const bashReading reading(command);
	const auto isRunning = [&](const shellCall& call) {
		return reading.isShell(call) || text::isOneOf(reading.programOf(call), {"eval", "source", "."});
	};
	if(!reading.isWhole() || std::ranges::any_of(reading.calls(), isRunning)) return command;
	cutting cuts(reading);
	for(const shellCall& call : reading.calls()) {
		const bool isShown = !call.outer && !call.next && !call.isWritingFile;
		if(!isShown || !text::isOneOf(reading.programOf(call), {"echo", "printf"})) continue;
		const std::size_t count = call.words.size();
		for(std::size_t index = call.program + 1; index < count; index++) {
			if(regex::matches(R"(~^(['"])\w+\1\z~)", reading.wordOf(call, index))) cuts.cut(call.words[index]);
		}
	}
	return cuts.rest(command);
}

std::string shellCommand::withPlainShellTexts(const std::string& command) {
	const bashReading reading(command);
	std::vector<textSpan> texts = reading.textsForShells();
	std::ranges::sort(texts, {}, &textSpan::start);
	std::string written;
	std::size_t from = 0;
	for(const textSpan& text : texts) {
		const std::optional<std::string> plain = escapedText(reading.textOf(text));
		if(!plain) continue;
		written += command.substr(from, text.start - from) + "'" + *plain + "'";
		from = text.end;
	}
	return written + command.substr(from);
}

std::string shellCommand::withoutComments(const std::string& command) {
	const bashReading reading(command);
	cutting cuts(reading);
	for(const textSpan& comment : reading.comments()) cuts.cut(comment);
	return cuts.rest(command);
}

std::string shellCommand::withoutPayloads(const std::string& command, const std::string& ft) {
	const bashReading reading(command);
	cutting cuts(reading);
	for(const shellCall& call : reading.calls()) {
		if(call.hereDocs.empty()) continue;
		const bool isPayload = isCommitOfInput(reading, call) || isCatForCommit(reading, call)
			|| isFtPayload(reading, call, ft);
		if(!isPayload) continue;
		for(const std::size_t index : call.hereDocs) {
			if(reading.hereDocs()[index].isOneQuotedText) cuts.cutHereDoc(reading.hereDocs()[index]);
		}
	}
	return cuts.rest(command);
}

std::string shellCommand::withoutRemoteWork(const std::string& command) {
	const std::string programs = remotePrograms();
	const bashReading reading(command);
	cutting cuts(reading);
	for(const shellCall& call : reading.calls()) {
		if(!call.isWhole || !regex::matches(programs, reading.programWordOf(call))) continue;
		cuts.cutBehind(call, call.program, call.runs);
		cutRemoteInput(cuts, call);
	}
	return cuts.rest(command);
}

std::string shellCommand::withoutSearches(const std::string& command) {
	const bashReading reading(command);
	cutting cuts(reading);
	for(const shellCall& call : reading.calls()) {
		const std::size_t index = searchIndex(reading, call);
		if(call.isWhole && index < call.words.size()) cuts.cutBehind(call, index, stayingIn(reading, call));
	}
	return cuts.rest(command);
}

std::string shellCommand::withoutProgramInput(const std::string& command) {
	const bashReading reading(command);
	cutting cuts(reading);
	for(const shellCall& call : reading.calls()) {
		if(!isKeepingInput(reading, call)) continue;
		cutOpeners(cuts, call);
		std::optional<std::size_t> before = call.previous;
		while(before && isPassing(reading, reading.calls()[*before])
			&& reading.programOf(reading.calls()[*before]) == "cat") {
			cutOpeners(cuts, reading.calls()[*before]);
			before = reading.calls()[*before].previous;
		}
	}
	return cuts.rest(command);
}

bool shellCommand::mayMatch(const std::string& pattern, const std::string& command) {
	return regex::matches(pattern, command) || regex::lastFailed();
}
