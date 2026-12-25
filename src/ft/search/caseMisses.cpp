#include "caseMisses.h"

#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "nameGlobs.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <cctype>

namespace {
	constexpr std::size_t SHOWN = 5;

	void addNew(Strings& texts, const Strings& more) {
		for(const std::string& text : more) {
			if(!text::isOneOf(text, texts)) texts.push_back(text);
		}
	}

	// The bytes of one element of a bracket expression: an escaped character, a class such as [:alpha:], or one byte.
	std::size_t elementWidth(const std::string& glob, std::size_t at) {
		if(glob[at] == '\\') return 2;
		if(glob.compare(at, 2, "[:") != 0) return 1;
		const std::size_t close = glob.find(":]", at + 2);
		if(close == text::npos) return 1;
		return close + 2 - at;
	}

	// The place of the ] that closes the bracket expression opening here, npos when none does. One that comes first in
	// it, also after the ! or ^ that negates, is a character of it.
	std::size_t closingBracket(const std::string& glob, std::size_t open) {
		const std::size_t length = glob.size();
		std::size_t at = open + 1;
		if(at < length && (glob[at] == '!' || glob[at] == '^')) at++;
		if(at < length && glob[at] == ']') at++;
		while(at < length && glob[at] != ']') at += elementWidth(glob, at);
		if(at >= length) return text::npos;
		return at;
	}

	// A bracket expression or an escaped character starting here; '' for anything else.
	std::string unitAt(const std::string& glob, std::size_t at) {
		if(glob[at] == '\\') return glob.substr(at, 2);
		if(glob[at] != '[') return "";
		const std::size_t close = closingBracket(glob, at);
		if(close == text::npos) return "";
		return glob.substr(at, close - at + 1);
	}

	std::string foldedCharacter(char character) {
		const std::string single(1, character);
		if(!std::isalpha(static_cast<unsigned char>(character))) return single;
		return "[" + text::lower(single) + text::upper(single) + "]";
	}

	// A letter or a range of letters in its other case: B for b, A-F for a-f; '' for anything else.
	std::string inOtherCase(const std::string& element) {
		const std::string lower = text::lower(element);
		const std::string upper = text::upper(element);
		if(lower == upper || element.front() == '\\' || element.front() == '[') return "";
		if(element == lower) return upper;
		if(element == upper) return lower;
		return "";
	}

	// The element of a bracket expression that starts here, a range such as a-z as one.
	std::string elementAt(const std::string& expression, std::size_t at) {
		const std::size_t width = elementWidth(expression, at);
		const bool isRange = width == 1 && at + 3 < expression.size() && expression[at + 1] == '-';
		if(isRange) return expression.substr(at, 3);
		return expression.substr(at, width);
	}

	// A bracket expression with each letter and range of letters in both cases. One of all but some is left as it is:
	// in both cases it would leave out names that it takes.
	std::string foldedExpression(const std::string& expression) {
		if(expression[1] == '!' || expression[1] == '^') return expression;
		std::string folded = "[";
		const std::size_t end = expression.size() - 1;
		std::size_t at = 1;
		while(at < end) {
			const std::string element = elementAt(expression, at);
			const std::string other = inOtherCase(element);
			folded += element;
			if(!text::contains(expression, other)) folded += other;
			at += element.size();
		}
		return folded + "]";
	}

	// The name of the path is matched by the last name of the glob, brace lists read.
	bool isTakenBy(const std::string& lastName, const std::string& path) {
		return nameGlobs::anyMatch(files::nameOf(path), nameGlobs::expanded(lastName));
	}

	// The glob matches the path as it is written, so it was passed over because a file has the brackets in its name.
	bool isMatchedAsGiven(const std::string& path, const Strings& globs) {
		return std::any_of(globs.begin(), globs.end(), [&](const std::string& glob) {
			return text::contains(glob, "[") && isTakenBy(files::nameOf(glob), path);
		});
	}
}

void caseMisses::add(const std::string& path, const Strings& globs) {
	addNew(paths[path], globs);
}

void caseMisses::absorb(const caseMisses& other) {
	for(const auto& [path, globs] : other.paths) add(path, globs);
}

Strings caseMisses::globs() const {
	Strings all;
	for(const auto& [path, globs] : paths) addNew(all, globs);
	return all;
}

caseMisses caseMisses::kept(const std::function<bool(const std::string&)>& keep) const {
	caseMisses chosen;
	for(const auto& [path, globs] : paths) {
		if(keep(path)) chosen.add(path, globs);
	}
	return chosen;
}

std::string caseMisses::words(const std::string& selector) const {
	caseMisses inOtherCase;
	caseMisses asGiven;
	for(const auto& [path, globs] : paths) {
		if(isMatchedAsGiven(path, globs)) {
			asGiven.add(path, globs);
		} else {
			inOtherCase.add(path, globs);
		}
	}
	Strings parts;
	if(!inOtherCase.paths.empty()) parts.push_back(inOtherCase.listed("case is ignored"));
	if(!asGiven.paths.empty()) parts.push_back(asGiven.listed("its brackets are read as a set of characters"));
	if(!parts.empty() && !selector.empty()) parts.push_back(selector + " selects them");
	return text::join("; ", parts);
}

bool caseMisses::areTakenByFoldedGlobs() const {
	return std::all_of(paths.begin(), paths.end(), [](const auto& missed) {
		return std::any_of(missed.second.begin(), missed.second.end(), [&](const std::string& glob) {
			// Any other letter is folded.
			if(glob.find_first_of("[\\") == text::npos) return true;
			const std::string lastName = files::nameOf(glob);
			const std::string folded = foldedGlob(lastName);
			return folded != lastName && isTakenBy(folded, missed.first);
		});
	});
}

void caseMisses::writeNote(const std::string& selector) const {
	ftReport::note(words(selector));
}

std::string caseMisses::clause(const std::string& selector) const {
	const std::string said = words(selector);
	if(said.empty()) return "";
	return "; " + said;
}

std::string caseMisses::foldedGlob(const std::string& glob) {
	std::string folded;
	std::size_t at = 0;
	while(at < glob.size()) {
		const std::string unit = unitAt(glob, at);
		if(unit.empty()) {
			folded += foldedCharacter(glob[at]);
			at++;
			continue;
		}
		if(unit.front() == '[') {
			folded += foldedExpression(unit);
		} else {
			folded += unit;
		}
		at += unit.size();
	}
	return folded;
}

std::string caseMisses::listed(const std::string& condition) const {
	Strings names;
	for(const auto& [path, globs] : paths) names.push_back(shownPath::marked(path));
	return counted() + " " + text::join(",", globs()) + " if " + condition + ": " + briefList::of(names, SHOWN);
}

// "3 more files match", or "3 more entries match" when a folder is among them.
std::string caseMisses::counted() const {
	const long long count = static_cast<long long>(paths.size());
	for(const auto& [path, globs] : paths) {
		if(fileTree::isFolder(path)) return quantity::of(count, "more entry matches", "more entries match");
	}
	return quantity::of(count, "more file matches", "more files match");
}
