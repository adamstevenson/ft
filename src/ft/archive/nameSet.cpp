#include "nameSet.h"

namespace {
	// FNV-1a.
	constexpr std::uint64_t EMPTY_HASH = 14695981039346656037U;

	std::uint64_t extended(std::uint64_t hash, char letter) {
		constexpr std::uint64_t PRIME = 1099511628211U;
		return (hash ^ static_cast<unsigned char>(letter)) * PRIME;
	}

	std::uint64_t extended(std::uint64_t hash, const std::string& letters) {
		for(const char letter : letters) hash = extended(hash, letter);
		return hash;
	}
}

void nameSet::insert(const std::string& name) {
	hashes.insert(extended(EMPTY_HASH, name));
	names.insert(name);
}

std::string nameSet::firstAbove(const std::string& name) const {
	if(names.empty()) return "";
	std::uint64_t hash = EMPTY_HASH;
	const std::size_t length = name.size();
	for(std::size_t index = 0; index < length; index++) {
		if(name[index] == '/' && hashes.contains(hash)) {
			const std::string above = name.substr(0, index);
			if(names.contains(above)) return above;
		}
		hash = extended(hash, name[index]);
	}
	return "";
}

nameSet::trail::trail(const nameSet& links) : links(links), hashesOfWay({EMPTY_HASH}) {}

void nameSet::trail::enter(const std::string& folder) {
	const std::size_t reached = ownPath.size();
	if(!ownPath.empty()) ownPath += "/";
	ownPath += folder;
	hashesOfWay.push_back(extended(hashesOfWay.back(), ownPath.substr(reached)));
}

void nameSet::trail::leave() {
	hashesOfWay.pop_back();
	ownPath.resize(ownPath.find_last_of('/') + 1);
	if(!ownPath.empty()) ownPath.pop_back();
}

bool nameSet::trail::isAtLink() const {
	return links.hashes.contains(hashesOfWay.back()) && links.contains(ownPath);
}
