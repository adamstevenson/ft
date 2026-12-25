#include "modeWords.h"

#include "wording.h"

namespace {
	struct modeBit {
		mode_t bit;
		const char* name;
	};
	constexpr modeBit RIGHTS[] = {{4, "read"}, {2, "write"}, {1, "execute"}};
	constexpr modeBit SPECIAL_BITS[] = {{04000, "setuid"}, {02000, "setgid"}, {01000, "sticky"}};

	std::string rightsText(mode_t bits) {
		Strings names;
		for(const modeBit& right : RIGHTS) {
			if((bits & right.bit) != 0) names.push_back(right.name);
		}
		if(names.empty()) return "nothing";
		return text::join("/", names);
	}

	void addChanges(Strings& changes, const std::string& verb, mode_t bits) {
		for(const modeBit& right : RIGHTS) {
			Strings whom;
			for(const modeWords::permissionClass& who : modeWords::CLASSES) {
				if((bits & (right.bit << who.shift)) != 0) whom.push_back(who.name);
			}
			if(!whom.empty()) changes.push_back(verb + " " + right.name + " for " + briefList::joined(whom));
		}
		for(const modeBit& special : SPECIAL_BITS) {
			if((bits & special.bit) != 0) changes.push_back(verb + " " + special.name);
		}
	}
}

std::string modeWords::of(mode_t mode) {
	Strings parts;
	for(const permissionClass& who : CLASSES) {
		parts.push_back(std::string(who.name) + " " + rightsText((mode >> who.shift) & 7));
	}
	for(const modeBit& special : SPECIAL_BITS) {
		if((mode & special.bit) != 0) parts.push_back(special.name);
	}
	return text::join(", ", parts);
}

std::string modeWords::change(mode_t before, mode_t after) {
	Strings changes;
	addChanges(changes, "adds", after & ~before);
	addChanges(changes, "removes", before & ~after);
	return text::join("; ", changes);
}
