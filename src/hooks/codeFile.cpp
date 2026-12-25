#include "codeFile.h"

#include "files.h"
#include "regex.h"

namespace {
	constexpr std::size_t SNIFFED_BYTES = 4096;
	const Strings SCRIPTS_AND_STYLES = {"php", "class", "js", "mjs", "ts", "vue", "scss", "css"};

	// Every quoted text, comment and here-document of PHP. One that is not closed runs to the end of the file, as it
	// does for PHP.
	const std::string PHP_QUOTED =
		R"re("(?:[^"\\]++|\\.)*+(?:"|\\?\z)|'(?:[^'\\]++|\\.)*+(?:'|\\?\z)|`(?:[^`\\]++|\\.)*+(?:`|\\?\z))re"
		R"re(|/\*.*?(?:\*/|\z)|(?://|\#(?!\[))(?:(?!\?>)[^\n])*+)re"
		R"re(|<<<[ \t]*(['"]?)(\w+)\1[ \t]*\n.*?(?:^[ \t]*\2\b|\z))re";
	// The page around <?php ... ?> is passed over, since an apostrophe in it opens no text.
	const std::string PHP_TEXTS = R"re(~(?:\A(?=.*?<\?)|\?>).*?(?:<\?|\z)(*SKIP)(*F)|)re" + PHP_QUOTED + "~sm";
	// The other way round: that page, and no ?> in a text.
	const std::string PHP_PAGE = R"re(~(?:\A|\?>).*?(?:<\?|\z)|(?:)re" + PHP_QUOTED + ")(*SKIP)(*F)~sm";
	// The same of the other languages, where only a raw text of C++ and one in ` run over several lines. A quote behind
	// a backslash opens none, as in a pattern of JavaScript.
	const std::string OTHER_TEXTS = R"re(~\bR"([^\s()\\]*)\(.*?(?:\)\1"|\z))re"
		R"re(|"(?:[^"\\\n]++|\\.)*+"|'(?:[^'\\\n]++|\\.)*+'|`(?:[^`\\]++|\\.)*+(?:`|\\?\z))re"
		R"re(|/\*.*?(?:\*/|\z)|//[^\n]*+|\\.(*SKIP)(*F)~s)re";

	const std::string QUOTED_ON_LINE = R"re((?:"(?:[^"\\]|\\.)*+"|'(?:[^'\\]|\\.)*+'|`(?:[^`\\]|\\.)*+`))re";
	const std::string COMMENT_BEHIND = R"re((?<!:)//.*|/\*.*?(?:\*/|$))re";
	const std::string PHP_COMMENT_BEHIND = COMMENT_BEHIND + R"re(|(?<!\S)\#(?!\[).*)re";

	// Reads a page piece by piece, as the PHP in it may stand inside a script.
	class pageScripts {
	public:
		// The piece with only the line breaks left of what is outside of its scripts.
		std::string in(std::string_view piece) {
			std::string code;
			std::size_t from = 0;
			regex::eachSpan("~</?script\\b~i", piece, [&](std::size_t start, std::size_t) {
				code += codeOf(piece.substr(from, start - from));
				isInScript = piece[start + 1] != '/';
				from = start;
				return true;
			});
			return code + codeOf(piece.substr(from));
		}

	private:
		bool isInScript = false;

		std::string codeOf(std::string_view text) const {
			if(isInScript) return std::string(text);
			return text::repeat("\n", text::countOf(text, "\n"));
		}
	};
}

const Strings codeFile::COMPILED = {"c", "cc", "cpp", "cxx", "h", "hh", "hpp", "hxx"};

codeFile::codeFile(const std::string& path) : extension(text::lower(files::extensionOf(path))) {}

bool codeFile::isCode() const {
	return text::isOneOf(extension, SCRIPTS_AND_STYLES) || isCompiled();
}

// *item = 1; is no line of a block comment, and #[Attribute] is code.
bool codeFile::isComment(const std::string& line) const {
	if(regex::matches(R"(~^\s*(?://|/\*|\*(?:\s|/|\*|$))~)", line)) return true;
	return isPhp() && regex::matches(R"(~^\s*#(?!\[)~)", line);
}

std::string codeFile::withoutComment(const std::string& line) const {
	std::string comment = COMMENT_BEHIND;
	if(isPhp()) comment = PHP_COMMENT_BEHIND;
	return regex::replace("~" + QUOTED_ON_LINE + "(*SKIP)(*F)|" + comment + "~", "", line);
}

std::vector<bool> codeFile::linesInText(const std::string& content) const {
	std::string texts = OTHER_TEXTS;
	if(isPhp()) texts = PHP_TEXTS;
	std::vector<bool> areInText(static_cast<std::size_t>(text::countOf(content, "\n")) + 1);
	std::size_t line = 0;
	std::size_t counted = 0;
	regex::eachSpan(texts, content, [&](std::size_t start, std::size_t end) {
		for(; counted < end; counted++) {
			if(content[counted] != '\n') continue;
			line++;
			areInText[line] = counted >= start;
		}
		return true;
	});
	return areInText;
}

std::string codeFile::withoutPage(const std::string& content) const {
	pageScripts scripts;
	if(extension == "vue") return scripts.in(content);
	if(!isPhp()) return content;
	const std::string_view whole = content;
	std::string code;
	std::size_t from = 0;
	regex::eachSpan(PHP_PAGE, whole, [&](std::size_t start, std::size_t end) {
		code += whole.substr(from, start - from);
		code += scripts.in(whole.substr(start, end - start));
		from = end;
		return true;
	});
	code += whole.substr(from);
	return code;
}

codeFile::lineCounts codeFile::countsOf(const std::string& text) const {
	lineCounts counts;
	for(const std::string& line : text::split("\n", text)) {
		if(text::trim(line).empty()) continue;
		if(isComment(line)) {
			counts.comment++;
		} else {
			counts.code++;
		}
	}
	return counts;
}

std::string codeFile::scriptLanguage(const std::string& path) {
	if(!files::isFile(path)) return "";
	return languageNamedIn(files::readPart(path, 0, SNIFFED_BYTES).value_or(""));
}

std::string codeFile::languageNamedIn(const std::string& content) {
	const std::optional<regex::match> found = regex::first(R"(~\A#!.*\b(php|node)\b~)", content);
	if(!found) return "";
	return (*found)[1];
}
