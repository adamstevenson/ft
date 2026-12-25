#include "syntaxCheck.h"

#include "editAdvice.h"
#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "json.h"
#include "process.h"
#include "regex.h"
#include "temporaryFile.h"

#include <algorithm>
#include <cstdlib>

namespace {
	// Past the end of the text, comment or character that starts at a place. A comment that is never closed ends there.
	std::size_t endOfToken(std::string_view content, std::size_t at) {
		if(content[at] == '"') {
			for(at++; at < content.size() && content[at] != '"'; at++) {
				if(content[at] == '\\') at++;
			}
			return std::min(at + 1, content.size());
		}
		if(content.substr(at, 2) == "//") return std::min(content.find('\n', at), content.size());
		if(content.substr(at, 2) != "/*") return at + 1;
		const std::size_t end = content.find("*/", at + 2);
		if(end == text::npos) return at + 1;
		return end + 2;
	}

	// The content as strict JSON, with spaces in place of comments and commas after a last item.
	std::string withoutComments(std::string_view content) {
		std::string plain(content);
		std::size_t at = 0;
		// The place of the last token, and whether it is a comma that follows an item.
		std::size_t last = text::npos;
		bool isAfterItem = false;
		while(at < content.size()) {
			const std::size_t end = endOfToken(content, at);
			const bool isComment = content[at] == '/' && end > at + 1;
			if(isComment) {
				plain.replace(at, end - at, end - at, ' ');
			} else if(!text::contains(text::whitespace, content.substr(at, 1))) {
				if(isAfterItem && (content[at] == ']' || content[at] == '}')) plain[last] = ' ';
				isAfterItem = content[at] == ',' && last != text::npos && !text::contains("[{,:", content.substr(last, 1));
				last = at;
			}
			at = end;
		}
		return plain;
	}

	// The content with another character in place of each half of a surrogate pair written as an escape. The grammar
	// takes a half on its own, which the library does not.
	std::string withoutSurrogates(std::string_view content) {
		std::string plain(content);
		for(std::size_t at = plain.find('\\'); at != text::npos; at = plain.find('\\', at + 2)) {
			const std::string escape = text::lower(content.substr(at, 4));
			if(escape.starts_with("\\ud") && escape.find_first_of("89abcdef", 3) == 3) plain.replace(at + 2, 2, "00");
		}
		return plain;
	}

	// Whether node would take the kind of a script in the folder from a package.json there or above.
	bool isInPackage(const std::string& folder) {
		std::string above = files::resolved(folder).value_or("/");
		while(above != "/" && !files::exists(above + "/package.json")) above = files::folderOf(above);
		return files::exists(above + "/package.json");
	}

	// A new folder of this user alone, removed with this object if it is empty then.
	class privateFolder {
	public:
		privateFolder() {
			std::string pattern = files::temporaryFolder() + "/ft-check-XXXXXX";
			if(::mkdtemp(pattern.data()) != nullptr) ownPath = pattern;
		}
		~privateFolder() {
			if(!ownPath.empty()) files::removeFolder(ownPath);
		}
		privateFolder(const privateFolder&) = delete;
		privateFolder& operator=(const privateFolder&) = delete;

		// '' when it could not be made.
		const std::string& path() const { return ownPath; }

	private:
		std::string ownPath;
	};

	[[noreturn]] void refuseUnchecked() {
		fail("cannot check the result: no temporary file can be written in " + files::temporaryFolder()
			+ "; nothing was written; " + editAdvice::WRITE_UNCHECKED.onCommandLine);
	}
}

std::string jsonSyntax::problemIn(const std::string&, std::string_view content) const {
	const std::string plain = withoutSurrogates(encoding::withoutMark(content));
	const std::string problem = Json::parseAsWritten(plain, Json::ANY_DEPTH).problem;
	if(problem.empty()) return "";
	return "invalid JSON: " + problem;
}

std::string commentedJsonSyntax::problemIn(const std::string& path, std::string_view content) const {
	return jsonSyntax::problemIn(path, withoutComments(content));
}

// A package.json among or above the temporary files says nothing about this script, so one without a word on the kind
// of its scripts then stands beside the copy.
std::string checkerProgram::problemIn(const std::string& path, std::string_view content) const {
	if(isForeign(content)) return "";
	const std::string extension = text::lower(files::extensionOf(path));
	if(!isInPackage(files::temporaryFolder())) return problemOfCopy(files::temporaryFolder(), extension, content);
	const privateFolder folder;
	if(folder.path().empty()) refuseUnchecked();
	const temporaryFile package = temporaryFile::at(folder.path() + "/package.json");
	if(!files::write(package.path(), "{}\n")) refuseUnchecked();
	return problemOfCopy(folder.path(), extension, content);
}

// The copy has the file's extension, or none as the file: node reads a script's kind from it. It is made under a name
// without one, as that gives a file only its owner can read.
std::string checkerProgram::problemOfCopy(const std::string& folder, const std::string& extension,
	std::string_view content) const {
	temporaryFile reserved("ft-check-", folder);
	if(reserved.path().empty()) refuseUnchecked();
	if(extension.empty()) return problemWritten(reserved.path(), content);
	const temporaryFile copy = temporaryFile::at(reserved.path() + "." + extension);
	if(!files::rename(reserved.path(), copy.path())) refuseUnchecked();
	reserved.forget();
	return problemWritten(copy.path(), content);
}

std::string checkerProgram::problemWritten(const std::string& copy, std::string_view content) const {
	if(!files::write(copy, content)) refuseUnchecked();
	return refusalOf(copy);
}

bool checkerProgram::isForeign(std::string_view content) const {
	if(checker.foreign.empty() || !content.starts_with("#!")) return false;
	return regex::matches(checker.foreign, content.substr(0, content.find('\n')));
}

// What the program says, on one line; '' when it takes the file, cannot read its kind or is not installed.
std::string checkerProgram::refusalOf(const std::string& path) const {
	if(process::find(checker.command[0]).empty()) return "";
	process::call call;
	call.command = checker.command;
	call.command.push_back(path);
	call.mergesErrors = true;
	const process::result result = process::run(call);
	if(result.exit == 0) return "";
	if(!checker.unread.empty() && regex::matches(checker.unread, result.output)) return "";
	Strings lines = regex::split("~\\s*\\n~", result.output, -1, false);
	lines.resize(std::min(lines.size(), checker.tellingLines));
	return checker.label + text::trim(text::join(" ", lines));
}
