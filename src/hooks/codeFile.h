#pragma once
#include "text.h"

#include <cstddef>
#include <string>
#include <vector>

// What the hooks take for code, in one place: a language is reviewed, linted and counted by all of them or by none.
class codeFile {
public:
	// Nobody writes a longer line: a program made it, or it is data.
	static constexpr std::size_t LONGEST_LINE = 2000;
	// Extensions of the C family, which has rules of its own.
	static const Strings COMPILED;

	explicit codeFile(const std::string& path);

	bool isCode() const;
	bool isPhp() const { return text::isOneOf(extension, {"php", "class"}); }
	bool isStyleSheet() const { return text::isOneOf(extension, {"css", "scss"}); }
	bool isCompiled() const { return text::isOneOf(extension, COMPILED); }
	bool mayDeclareTypes() const { return text::isOneOf(extension, {"ts", "vue"}); }
	// Whether a line is a comment and nothing else. A # begins one in PHP alone.
	bool isComment(const std::string& line) const;
	// The line less a comment behind its code. What looks like one inside quotes stays.
	std::string withoutComment(const std::string& line) const;
	// For each line of a text of this file, whether it begins inside a comment, a quoted text or a here-document. What it
	// begins with is then content, not the indentation of code.
	std::vector<bool> linesInText(const std::string& content) const;
	// The content of a file less the page around its code, line for line: what stands outside of <?php ... ?> in PHP
	// and outside of <script> in a component of Vue. A script in a page of PHP is code too.
	std::string withoutPage(const std::string& content) const;

	struct lineCounts {
		long long comment = 0;
		long long code = 0;
	};
	// The lines of a text of this file; a blank one is neither.
	lineCounts countsOf(const std::string& text) const;

	// The language the #! line of a file names: php, node or ''.
	static std::string scriptLanguage(const std::string& path);
	// The same of a file's content.
	static std::string languageNamedIn(const std::string& content);

private:
	std::string extension;
};
