#include "credentialReaders.h"

#include "files.h"
#include "modeWords.h"
#include "wording.h"

namespace {
	std::string article(const std::string& kind) {
		if(text::contains("aeiouAEIOU", kind.substr(0, 1))) return "an";
		return "a";
	}

	// "owner and group read it, not others": every class the mode lets read, and every class it does not.
	std::string readersOf(mode_t mode) {
		Strings may;
		Strings mayNot;
		for(const modeWords::permissionClass& who : modeWords::CLASSES) {
			if(modeWords::letsRead(mode, who)) {
				may.push_back(who.name);
			} else {
				mayNot.push_back(who.name);
			}
		}
		if(may.empty()) return "no one read it";
		const std::string words = briefList::joined(may) + " read it";
		if(mayNot.empty()) return words;
		return words + ", not " + briefList::joined(mayNot);
	}
}

std::string credentialReaders::words(const std::string& path, const std::string& kind) {
	if(kind.empty()) return "";
	const std::string looks = "; a value in it looks like " + article(kind) + " " + kind;
	const std::optional<struct stat> status = files::status(path);
	if(!status) return looks;
	const mode_t mode = status->st_mode & 0777;
	return looks + ", and mode " + text::format("%o", static_cast<unsigned>(mode)) + " lets " + readersOf(mode)
		+ " (" + modeWords::of(mode) + ")";
}
