#include "shellWords.h"

#include "files.h"

#include <algorithm>

namespace {
	const std::string OPERATORS = "|;&<>`";
	// What a backslash still escapes between double quotes.
	const std::string ESCAPED_IN_QUOTES = "\"\\$`\n";

	bool holds(const std::string& characters, char letter) {
		return characters.find(letter) != text::npos;
	}

	bool startsExpansion(const std::string& line, std::size_t at) {
		if(line[at] != '$' || at + 1 == line.size()) return false;
		const char next = line[at + 1];
		return holds("({_?@*#!$0123456789", next) || (next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z');
	}

	// Whether a $ starts $'x' or $"x", which a shell reads as one only outside quotes.
	bool startsQuote(const std::string& line, std::size_t at) {
		return line[at] == '$' && at + 1 < line.size() && holds("'\"", line[at + 1]);
	}

	// The shell syntax an unquoted character starts, '' for none.
	std::string syntaxAt(const std::string& line, std::size_t at) {
		const char letter = line[at];
		if(letter == '\n') return "a line break";
		if(startsExpansion(line, at) || startsQuote(line, at)) return "$";
		if(!holds(OPERATORS, letter)) return "";
		if(at + 1 < line.size() && line[at + 1] == letter) return {letter, letter};
		return {letter};
	}

	// The same for a character between double quotes, where a shell still expands and an operator is a character.
	std::string syntaxInQuotesAt(const std::string& line, std::size_t at) {
		if(line[at] == '`') return "`";
		if(startsExpansion(line, at)) return "$";
		return "";
	}

	// The folder as a glob that matches it alone.
	std::string asGlob(const std::string& folder) {
		std::string glob;
		for(const char letter : folder) {
			if(holds("\\*?[", letter)) glob += '\\';
			glob += letter;
		}
		return glob;
	}

	// The line without the blanks around it, which part no words. One at its end that a backslash escapes belongs to
	// the last word.
	std::string withoutOuterBlanks(const std::string& line) {
		const std::string started = text::trimLeft(line);
		const std::size_t length = text::trimRight(started).size();
		const std::size_t backslashes = length - text::trimRight(started.substr(0, length), "\\").size();
		return started.substr(0, length + backslashes % 2);
	}

	class lineReader {
	public:
		lineReader(std::string given, const Strings& verbatim) : line(std::move(given)), verbatim(verbatim) {}

		shellWords read() {
			const std::size_t size = line.size();
			for(at = 0; at < size; at++) take(line[at]);
			endWord();
			found.isClosed = quote == '\0';
			return found;
		}

	private:
		std::string line;
		const Strings& verbatim;
		std::size_t at = 0;
		shellWords found;
		std::string word;
		// Also for a word that is empty, as '' is.
		bool isInWord = false;
		bool isPattern = false;
		char quote = '\0';

		void take(char letter) {
			if(isEscaping(letter)) {
				at++;
				if(line[at] != '\n') add(line[at]);
			} else if(letter == quote) {
				quote = '\0';
			} else if(quote != '\0') {
				if(quote == '"' && found.syntax.empty() && !isInVerbatim()) found.syntax = syntaxInQuotesAt(line, at);
				add(letter);
			} else if(letter == '"' || letter == '\'') {
				quote = letter;
				isInWord = true;
			} else {
				takeUnquoted(letter);
			}
		}

		void takeUnquoted(char letter) {
			if(found.syntax.empty() && (letter == '\n' || !isInVerbatim())) found.syntax = syntaxAt(line, at);
			if(holds(" \t\r\n", letter)) {
				endWord();
				return;
			}
			if(letter == '#' && !isInWord) {
				passComment();
				return;
			}
			if(holds("*?[", letter) || (letter == '~' && !isInWord)) isPattern = true;
			add(letter);
		}

		// Up to the line break, which is the next character read.
		void passComment() {
			at = std::min(line.find('\n', at), line.size()) - 1;
		}

		bool isInVerbatim() const {
			return std::ranges::any_of(verbatim, [&](const std::string& start) { return text::startsWith(word, start); });
		}

		bool isEscaping(char letter) const {
			if(letter != '\\' || quote == '\'' || at + 1 == line.size()) return false;
			return quote == '\0' || holds(ESCAPED_IN_QUOTES, line[at + 1]);
		}

		void add(char letter) {
			word += letter;
			isInWord = true;
		}

		void endWord() {
			if(isInWord) found.words.push_back(word);
			if(isPattern) found.patterns.push_back(word);
			word.clear();
			isInWord = false;
			isPattern = false;
		}
	};
}

shellWords shellWords::of(const std::string& line, const Strings& verbatim) {
	return lineReader(withoutOuterBlanks(line), verbatim).read();
}

std::string shellWords::problem() const {
	if(!syntax.empty()) return "it holds shell syntax (" + syntax + ")";
	if(!isClosed) return "it leaves a quote open";
	return "";
}

std::string shellWords::expandedIn(const std::string& folder) const {
	for(const std::string& pattern : patterns) {
		if(pattern == "~" || text::startsWith(pattern, "~/")) return pattern;
		std::string path = pattern;
		if(!text::startsWith(pattern, "/")) path = asGlob(folder) + "/" + pattern;
		if(!files::matching(path).empty()) return pattern;
	}
	return "";
}
