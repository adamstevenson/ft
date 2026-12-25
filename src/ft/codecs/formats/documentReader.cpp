#include "documentReader.h"

#include "documentText.h"
#include "fail.h"

#include <utility>

namespace {
	// A key is text in JSON, so one within a key has its quotes escaped once more, which doubles the backslashes.
	constexpr int MOST_KEYS_IN_KEYS = 5;
}

std::optional<Json> documentReader::document() {
	std::optional<Json> finished = takeValue();
	while(isSound && !open.empty()) {
		if(finished) addMember(std::move(*finished));
		finished = nextNode();
	}
	if(!isSound || !rest.empty()) return std::nullopt;
	return finished;
}

Json documentReader::broken() {
	isSound = false;
	rest = {};
	return nullptr;
}

std::string_view documentReader::take(std::uint64_t length) {
	if(length > rest.size()) {
		broken();
		return {};
	}
	const std::string_view taken = rest.substr(0, length);
	rest.remove_prefix(length);
	return taken;
}

std::optional<Json> documentReader::opened(container next) {
	open.push_back(std::move(next));
	return std::nullopt;
}

std::string documentReader::nameOf(const Json& key) const {
	return documentText::keyOf(key);
}

std::string documentReader::ownerOf(const Json&) const {
	return "";
}

std::string documentReader::freeNameOf(const Json& key) {
	container& map = open.back();
	const std::string name = nameOf(key);
	if(!map.value.has(name)) return name;
	const std::string owner = ownerOf(key);
	std::string freeName = name + " (" + owner + ")";
	if(!owner.empty() && !map.value.has(freeName)) return freeName;
	int& number = map.numbers.try_emplace(name, 1).first->second;
	do {
		number++;
		freeName = name + " (" + std::to_string(number) + ")";
	} while(map.value.has(freeName));
	return freeName;
}

void documentReader::addMember(Json member) {
	container& innermost = open.back();
	if(innermost.value.isObject() && !innermost.key) {
		innermost.key = freeNameOf(member);
		keysAround--;
		return;
	}
	if(innermost.value.isObject()) {
		innermost.value[*innermost.key] = std::move(member);
		innermost.key.reset();
	} else {
		innermost.value.push(std::move(member));
	}
	innermost.left--;
}

std::optional<Json> documentReader::nextNode() {
	const container& innermost = open.back();
	if(innermost.key) return takeValue();
	if(innermost.left == 0 || (innermost.endsAtMark && takeEndMark())) {
		Json value = std::move(open.back().value);
		open.pop_back();
		return closed(std::move(value));
	}
	if(innermost.value.isObject()) enterKey();
	return takeValue();
}

void documentReader::enterKey() {
	keysAround++;
	if(keysAround <= MOST_KEYS_IN_KEYS) return;
	fail("this is not valid " + std::string(format) + ", or more than ft reads: its keys hold maps with keys of that"
		" kind, more than " + std::to_string(MOST_KEYS_IN_KEYS) + " within one another");
}
