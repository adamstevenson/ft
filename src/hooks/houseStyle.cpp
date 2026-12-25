#include "houseStyle.h"

#include "codeFile.h"
#include "files.h"
#include "regex.h"

#include <algorithm>
#include <optional>
#include <unordered_set>

namespace {
	constexpr std::size_t SHOWN_WIDTH = 90;
	constexpr std::size_t MOST_LISTED = 12;

	// One statement in braces and no else. With several statements the braces are needed.
	bool isBracedOneLineIf(const std::string& line) {
		if(text::contains(text::lower(line), "else")) return false;
		const auto body = regex::first(R"(~\bif\s*\(.+\)\s*\{\s*([^{}]*?;)\s*\}\s*$~)", line);
		return body && text::countOf((*body)[1], ";") == 1;
	}

	// ?? and ?-> and ?. are no ternaries.
	bool hasTernary(const std::string& line) {
		return regex::matches(R"(~\s\?\s[^:]*:~)", regex::replace(R"(~\?\?|\?->|\?\.~)", "", line));
	}

	// Names that PHP gives its own meaning to begin with __.
	Strings wrongNames(const std::string& line) {
		Strings wrong;
		for(const char* pattern : {R"(~\b(function)\s+([A-Za-z_]\w*)\s*\(~)", R"(~\b(class)\s+([A-Za-z_]\w*)~)"}) {
			const auto declared = regex::first(pattern, line);
			if(!declared || regex::matches("~^(?:__|[a-z][a-zA-Z0-9]*$)~", (*declared)[2])) continue;
			wrong.push_back((*declared)[1] + " " + (*declared)[2]);
		}
		return wrong;
	}

	// Written text, with what a line alone cannot tell of itself.
	struct writtenLine {
		std::string text;
		// The same less the page around the code.
		std::string code;
		// False for text that went into the middle of a line, whose beginning and end say nothing of the line's.
		bool isWhole = true;
		// The line above it, when that was written too.
		std::string above = "";
		// The next line of its file that is not blank, whoever wrote it.
		std::string below = "";
	};

	class lineRules {
	public:
		lineRules(const codeFile& file, const writtenLine& line) : file(file), line(line) {}

		std::vector<houseStyle::finding> findings() {
			if(line.isWhole) lookAtShape();
			if(!file.isComment(line.code)) lookAtCode(file.withoutComment(line.code));
			return found;
		}

	private:
		const codeFile& file;
		const writtenLine& line;
		std::vector<houseStyle::finding> found;

		void lookAtShape() {
			if(text::startsWith(line.text, " ")) add(true, "tabs", "indented with spaces; the house style is tabs");
			if(text::trim(line.text) == "{") lookAtBrace();
			if(file.isPhp() && line.below.empty() && text::trim(line.text) == "?>") {
				add(true, "close-tag", "trailing ?>; leave a PHP file open at the end");
			}
		}

		// A brace alone also opens a block that ends the life of what is in it, or an item of a list. In the C family the
		// first is so common that the rule is never a hard one.
		void lookAtBrace() {
			const bool belongsAbove = !file.isCompiled() && !file.isComment(line.above)
				&& regex::matches(R"(~[\w)\]>]\s*$~)", file.withoutComment(line.above));
			add(belongsAbove, "brace", "opening brace on its own line; it belongs at the end of the line above");
			if(belongsAbove) found.back().text = line.above + "\n" + line.text;
		}

		void lookAtCode(const std::string& code) {
			if(!file.isStyleSheet()) lookAtBranches(code);
			for(const std::string& name : wrongNames(code)) add(false, "name-case", name + " is not lowerCamelCase");
			if(regex::matches(R"(~\b(?:var_dump|print_r|console\.log|dd)\s*\(~)", code)) {
				add(false, "leftover", "debug output left in the code");
			}
			if(regex::matches(R"(~[=!]==?\s*(?:true|false)\b~i)", code)) {
				add(false, "redundant", "comparing against a boolean literal; test the value itself");
			}
		}

		// The @if of SCSS has no form without braces.
		void lookAtBranches(const std::string& code) {
			if(isBracedOneLineIf(code) && !regex::matches(R"(~^\s*else(?:if)?\b~i)", line.below)) {
				add(true, "one-line-if", "single-statement if with braces; drop them and let it read as one line");
			}
			if(hasTernary(code)) {
				add(!regex::matches("~[\"']~", code) && !mayBeType(code), "ternary",
					"looks like a ternary; prefer a plain if/else that reads like a sentence");
			}
		}

		// T extends U ? A : B is a type, which has no form with an if. A long one goes on below the line with extends,
		// which is not known when only the rest was written.
		bool mayBeType(const std::string& code) const {
			if(!file.mayDeclareTypes()) return false;
			if(!text::startsWith(text::trimLeft(code), "?")) return regex::matches(R"(~\bextends\b.*\?~)", code);
			return line.above.empty() || regex::matches(R"(~\bextends\b~)", line.above);
		}

		// The gate looks for a finding in the file, line by line, so one in a part of a line cannot hold a turn.
		void add(bool isMustFix, const std::string& rule, const std::string& message) {
			std::string shown = text::trimRight(line.text);
			if(shown.size() > SHOWN_WIDTH) shown = shown.substr(0, SHOWN_WIDTH) + " ...";
			found.push_back({isMustFix && line.isWhole, rule, message, line.text, shown});
		}
	};

	// The written lines as they stand in the content of their file, less those inside a text or a comment. The rest of the
	// file is only read for what it tells of them, and the code is that content less the page around it.
	std::vector<writtenLine> linesToJudge(const codeFile& file, const std::string& content, const std::string& code,
		Strings written) {
		std::erase_if(written, [](const std::string& line) { return line.size() > codeFile::LONGEST_LINE; });
		const std::unordered_set<std::string> wanted(written.begin(), written.end());
		const std::vector<bool> areInText = file.linesInText(content);
		const Strings codeLines = text::split("\n", code);
		std::unordered_set<std::string> standing;
		std::vector<writtenLine> lines;
		std::string above;
		std::size_t index = 0;
		for(const std::string& line : text::split("\n", content)) {
			const bool isInText = areInText[index];
			const std::string& codeLine = codeLines[index];
			index++;
			if(text::trim(line).empty()) continue;
			if(!lines.empty() && lines.back().below.empty()) lines.back().below = line;
			const bool isWritten = wanted.contains(line);
			if(isWritten) standing.insert(line);
			if(isWritten && !isInText) lines.push_back({.text = line, .code = codeLine, .above = above});
			above.clear();
			if(isWritten) above = line;
		}
		for(const std::string& line : written) {
			if(text::trim(line).empty() || standing.contains(line)) continue;
			lines.push_back({.text = line, .code = line, .isWhole = false});
		}
		return lines;
	}
}

std::string houseStyle::finding::key() const {
	return text::join(std::string(1, '\0'), {std::to_string(isMustFix), rule, message, text, shown});
}

Json houseStyle::finding::stored() const {
	std::string severity = "soft";
	if(isMustFix) severity = "hard";
	return Json::object({{"severity", severity}, {"rule", rule}, {"message", message}, {"text", text}, {"line", shown}});
}

houseStyle::finding houseStyle::finding::from(const Json& stored) {
	return {stored["severity"].textView() == "hard", stored["rule"].text(), stored["message"].text(),
		stored["text"].text(), stored["line"].text()};
}

std::string houseStyle::finding::words(const std::string& path) const {
	return files::nameOf(path) + ": " + message + "\n    " + shown;
}

std::string houseStyle::listed(const Strings& findings) {
	const std::size_t count = findings.size();
	const std::size_t shown = std::min(count, MOST_LISTED);
	std::string lines;
	for(std::size_t index = 0; index < shown; index++) lines += "- " + findings[index] + "\n";
	if(count > shown) lines += "- and " + std::to_string(count - shown) + " more\n";
	return lines;
}

// Without its file nothing tells a text of a page from a piece of code, so it is taken for code.
std::vector<houseStyle::finding> houseStyle::in(const std::string& path, const std::string& written) {
	const codeFile file(path);
	const std::string given = text::replace("\r\n", "\n", written);
	const std::optional<std::string> onDisk = files::read(path);
	const std::string content = text::replace("\r\n", "\n", onDisk.value_or(given));
	std::string code = content;
	if(onDisk) code = file.withoutPage(content);
	std::vector<finding> found;
	std::unordered_set<std::string> known;
	for(const writtenLine& line : linesToJudge(file, content, code, text::split("\n", given))) {
		for(const finding& each : lineRules(file, line).findings()) {
			if(known.insert(each.key()).second) found.push_back(each);
		}
	}
	return found;
}
