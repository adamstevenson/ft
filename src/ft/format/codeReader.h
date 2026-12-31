#pragma once
#include "perlTexts.h"
#include "rawText.h"
#include "regex.h"
#include "text.h"

#include <deque>
#include <string>
#include <string_view>
#include <vector>

// How a language sets text and comments apart from code.
struct codeLexis {
	Strings lineComments = {"//"};
	bool hasBlockComments = true;
	std::string quotes = "\"'`";
	// Of those, the ones whose text may run over several lines; any other ends with its line, closed or not.
	std::string longQuotes = "`";
	// Of those, the ones in whose text a backslash is a character like any other.
	std::string rawQuotes = "";
	// Whether three quotes open a text that runs to the next three.
	bool hasTripleQuotes = false;
	// A pattern whose first group is the word that ends a here-document; '' for a language without them. It starts with
	// \G, as only the << at hand is asked about.
	std::string heredoc = "";
	// The characters after << of which one lets that word stand indented; '' where it always may.
	std::string indentedHeredocs = "";
	// Whether lines such as #if and #else choose between alternatives.
	bool hasPreprocessor = false;
	// Whether ' also marks a lifetime, as in Rust, and so opens a text only around one character.
	bool hasLifetimes = false;
	// Finds the texts without escapes; none for a language that has none, or writes them with a quote of their own.
	rawText::finder rawTextAt = nullptr;
	// Whether a \ is a character like any other between three quotes too.
	bool hasRawTriples = false;
	// Whether @"..." is a text without escapes that may run over lines, a quote in it written as two, as in C#.
	bool hasVerbatimTexts = false;
	// Whether ' may stand between the digits of a number, as in C++.
	bool hasDigitSeparators = false;
	// Whether a constructor gives its members values between its ) and its body, as in C++: : size{0}.
	bool hasInitializers = false;
	// Whether url(...) holds an address as it is, in which // starts no comment. In PHP that is only so in the page.
	bool hasPlainUrls = false;
	// The characters that, last on a line, carry a declaration on to the next one.
	std::string carriers = "=,\\";
	// Whether it is JavaScript, which has /patterns/ and, in a ` text, code between ${ and }.
	bool isJavascript = false;
	// Whether it is a shell, which has code between $( and ) in a " text, and numbers between (( and )).
	bool isShell = false;
	// Whether it is Perl, which has /patterns/ and the texts perlTexts finds.
	bool isPerl = false;
	// Whether the \ of ESCAPE '\' is a character like any other, as in SQL.
	bool hasEscapeClauses = false;
	// Whether it is PHP, whose code stands between <? and ?> in a page.
	bool isInPages = false;
};

// Reads the lines of a text in order and shows a visitor each character of code and its place in the line, those inside
// texts and comments left out. The quote that opens a text is shown, so that a line ending in a text does not seem to
// end before it. A /pattern/ counts as a text. Of the page around PHP the braces are shown, since its scripts and
// styles have blocks too.
class codeReader {
public:
	// The lexis must outlive it.
	explicit codeReader(const codeLexis& lexis) : lexis(lexis) {}

	// Whether both, at the end of a line, read all that follows alike.
	bool isAlike(const codeReader& other) const;

	// The text starts in the page around the code, not in the code.
	void startInPage() { isInPage = true; }

	template<typename Visitor>
	void readLine(std::string_view line, const Visitor& visit) {
		if(lexis.isPerl) followPod(line);
		const std::size_t length = line.size();
		std::size_t codeEnd = 0;
		for(std::size_t at = codeStart(line); at < length; at++) {
			const std::size_t place = at;
			const char character = line[at];
			if(lexis.isInPages && (character == '<' || character == '?') && crossesToOrFromPage(line, at)) {
				at++;
			} else if(isInComment) {
				at = line.find("*/", at);
				if(at == text::npos) break;
				isInComment = false;
				at++;
			} else if(quote != '\0') {
				at = readInText(line, at);
			} else if(!rawTextEnd.empty()) {
				at = readInRawText(line, at);
			} else if(perlText.isOpen()) {
				at = perlTexts::readOn(line, at, perlText);
			} else if(urlParentheses == 0 && startsComment(line, at)) {
				at = lastOfComment(line, at);
			} else if(lexis.hasBlockComments && !isInPage && urlParentheses == 0 && line.substr(at, 2) == "/*"
				&& !isInPathPattern(line, at)) {
				isInComment = true;
				at++;
			} else if(character == '\\' && !lexis.isPerl && at + 1 < length && isQuote(line[at + 1])) {
				at++;
			} else if(character != ' ' && character != '\t') {
				const char shown = enclosed(character);
				if(lexis.hasPlainUrls) followUrl(line, at);
				if(lexis.isShell) followArithmetic(line, at);
				if(lexis.isShell) followSubstitution(character);
				if(lexis.hasDigitSeparators) at = lastOfNumber(line, at);
				if(lexis.rawTextAt != nullptr) at = openRawText(line, at);
				if(lexis.isPerl) at = readPerlText(line, at, perlTexts::quotedAt(line, at));
				if(isQuote(character) && opensText(line, at)) at = openText(line, at);
				if(character == '/') at = endOfPattern(line, at);
				if(character == '<') openHeredoc(line, at);
				last = shown;
				codeEnd = place + 1;
				visit(shown, place);
			}
		}
		if(lexis.isPerl && codeEnd > 0) mayStartWithPattern = mayPrecedePattern(line.substr(0, codeEnd));
		endLine();
	}

	// Whether the next line goes on with a text that this one left open.
	bool isInText() const {
		return quote != '\0' || !insertions.empty() || !heredocs.empty() || !rawTextEnd.empty() || perlText.isOpen();
	}

	// Whether the next line starts inside a comment or a text. The code of a ${ in a text is outside it.
	bool isAwayFromCode() const {
		return isInComment || quote != '\0' || !heredocs.empty() || !rawTextEnd.empty() || perlText.isOpen();
	}

	bool isInBlockComment() const { return isInComment; }

	// Perl's documentation runs from a line such as =head1 to one with =cut. These tell of a line in code or in it.
	static bool startsPod(std::string_view line);
	static bool endsPod(std::string_view line) { return line.starts_with("=cut"); }

	// The text starts in that documentation.
	void startInPod() { isInPod = true; }

	// Whether a comment that runs to the end of the line starts here.
	bool startsComment(std::string_view line, std::size_t at) const;

private:
	// Code inside a text: that of ${ in a ` text, or of $( in a " text of a shell.
	struct insertion {
		char quote;
		char opening;
		char closing;
		// How many of its brackets are open in it.
		std::size_t open = 0;

		bool operator==(const insertion&) const = default;
	};

	// The word that ends a here-document, and the blanks that may stand before it.
	struct heredocEnding {
		std::string word;
		std::string_view indent;

		bool operator==(const heredocEnding&) const = default;
	};

	const codeLexis& lexis;
	bool isInComment = false;
	// Whether it is in Perl's documentation, where the word that ends the here-document of an example stands indented.
	bool isInPod = false;
	// The quote that opened the text being read; '\0' outside one.
	char quote = '\0';
	bool isTriple = false;
	bool isVerbatim = false;
	bool hasEscapes = true;
	// Whether it ends with its line even if its quote may run over several.
	bool endsWithLine = false;
	// Those open, the innermost last.
	std::vector<insertion> insertions;
	bool isInPage = false;
	// The quote left open where the page and the code met last, on either side.
	char quoteAcross = '\0';
	// The last character shown.
	char last = '\0';
	// Whether a / that starts the next line of Perl opens a pattern, as after an or.
	bool mayStartWithPattern = true;
	// Those of the here-documents still to be read, one after the other.
	std::deque<heredocEnding> heredocs;
	// What ends the raw text being read, '' outside one.
	std::string rawTextEnd;
	perlTexts::reading perlText;
	// How many parentheses are open from that of url( on, 0 outside one.
	std::size_t urlParentheses = 0;
	// How many parentheses are open from the (( of a shell's numbers on, in which a << shifts; 0 outside them.
	std::size_t numberParentheses = 0;
	// The same from the $( of a shell on, outside a text.
	std::size_t substitutionParentheses = 0;
	// From where on a [ in a /pattern/ is known to have no ] on this line, so that the rest is searched once.
	std::size_t unclosedFrom = text::npos;
	// Whether the rest of the line is known to have no */, for the same reason.
	bool hasNoCommentEnd = false;

	bool isQuote(char character) const { return lexis.quotes.find(character) != std::string::npos; }
	void followPod(std::string_view line);
	// Whether a quote found in code opens a text there.
	bool opensText(std::string_view line, std::size_t at) const;
	bool isLifetime(std::string_view line, std::size_t at) const;
	bool isInTagText(std::string_view line, std::size_t at) const;
	// Whether the // of an address stands there, as in http://.
	bool isInAddress(std::string_view line, std::size_t at) const;
	// Whether the /* there is that of src/* between two tags of JavaScript: it follows a word and nothing closes it.
	bool isInPathPattern(std::string_view line, std::size_t at);
	// Whether it is no code of PHP: a page around it, or another language.
	bool isOutsidePhp() const { return isInPage || !lexis.isInPages; }
	void followUrl(std::string_view line, std::size_t at);
	void followArithmetic(std::string_view line, std::size_t at);
	void followSubstitution(char character);
	// Where the code of a line starts: past the word that ends a here-document, at the line's end while it runs on.
	std::size_t codeStart(std::string_view line);
	// Whether the word that ends a here-document ends it before the rest of its line.
	bool endsHeredocBefore(std::string_view rest) const;
	void openHeredoc(std::string_view line, std::size_t at);
	bool crossesToOrFromPage(std::string_view line, std::size_t at);
	// These give the place of the last character they read, the place itself when nothing of theirs is there.
	std::size_t openText(std::string_view line, std::size_t at);
	bool isEscapeClause(std::string_view line, std::size_t at) const;
	// Whether code inside the text being read opens there.
	bool opensInsertion(std::string_view line, std::size_t at) const;
	std::size_t readInText(std::string_view line, std::size_t at);
	std::size_t openRawText(std::string_view line, std::size_t at);
	std::size_t readInRawText(std::string_view line, std::size_t at);
	std::size_t readPerlText(std::string_view line, std::size_t at, const perlTexts::opened& opened);
	static std::size_t lastOfNumber(std::string_view line, std::size_t at);
	std::size_t lastOfComment(std::string_view line, std::size_t at) const;
	// The / that closes the pattern opened here, or the place itself when the / divides or closes a tag.
	std::size_t endOfPattern(std::string_view line, std::size_t at);
	bool mayPrecedePattern(std::string_view before) const;
	// The character to show: the bracket that ends an insertion goes on with its text, and shows as the quote of it.
	char enclosed(char character);
	void endLine();
};
