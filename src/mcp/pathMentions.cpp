#include "pathMentions.h"

#include "shownPath.h"

#include <algorithm>

namespace {
	// A byte of a character beyond ASCII belongs to a word too.
	bool isWordByte(char byte) {
		return text::isWordByte(byte) || static_cast<unsigned char>(byte) >= 0x80;
	}

	bool startsWord(std::string_view line, std::size_t at) {
		if(at == 0) return true;
		const char before = line[at - 1];
		return !isWordByte(before) && std::string_view("./-~").find(before) == text::npos;
	}

	// Whether a path that ends before the rest is whole there. A dot goes on with it only when a word follows, and a dash
	// never does: grep writes a line beside a match as a.txt-12-text.
	bool endsPath(std::string_view rest) {
		if(text::startsWith(rest, "/")) rest.remove_prefix(1);
		if(rest.empty()) return true;
		if(rest[0] == '.') return rest.size() == 1 || !isWordByte(rest[1]);
		return !isWordByte(rest[0]) && rest[0] != '/';
	}

	std::size_t commonLength(std::string_view one, std::string_view other) {
		return static_cast<std::size_t>(std::ranges::mismatch(one, other).in1 - one.begin());
	}
}

pathMentions::pathMentions(const Strings& paths, const std::string& base) {
	const std::string folder = text::trimRight(base, "/");
	for(const std::string& path : paths) {
		if(path.empty()) continue;
		// A listing writes a line break in a name as \n, and data may hold the name as it is.
		for(const std::string& form : {path, shownPath::from(folder, path)}) {
			forms.emplace(form, path);
			forms.emplace(shownPath::onOneLine(form), path);
		}
	}
}

std::unordered_set<std::string> pathMentions::in(const Strings& lines) const {
	std::unordered_set<std::string> named;
	for(const std::string& line : lines) {
		const std::string_view whole = line;
		std::size_t at = 0;
		while(at < whole.size()) {
			auto form = forms.end();
			if(startsWord(whole, at)) form = formAt(whole.substr(at));
			if(form == forms.end()) {
				at++;
			} else {
				named.insert(form->second);
				at += form->first.size();
			}
		}
	}
	return named;
}

// Every form the text starts with sorts between that form and the text, so the last one not past the text is the
// longest of them, or shows how much of the text a shorter one can share.
std::map<std::string, std::string, std::less<>>::const_iterator pathMentions::formAt(std::string_view text) const {
	std::string_view sought = text;
	while(!sought.empty()) {
		const auto after = forms.upper_bound(sought);
		if(after == forms.begin()) return forms.end();
		const auto form = std::prev(after);
		std::size_t shared = commonLength(sought, form->first);
		if(shared == form->first.size()) {
			if(endsPath(text.substr(shared))) return form;
			shared--;
		}
		sought = sought.substr(0, shared);
	}
	return forms.end();
}
