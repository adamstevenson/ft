#pragma once
#include "json.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Reads a serialized document as JSON. The lists and maps it is still in lie on a stack of its own, so that memory
// bounds how deep they may go. Once something is wrong, every later read is empty.
class documentReader {
public:
	virtual ~documentReader() = default;

	// Nothing when the text is not one whole document.
	std::optional<Json> document();

protected:
	// A list or a map that is not read to its end.
	struct container {
		Json value;
		// How many items or pairs are still to come, the most there can be when a mark ends it.
		std::uint64_t left;
		bool endsAtMark = false;
		// Of the value read next. A map without one has its next key read first.
		std::optional<std::string> key = std::nullopt;
		// The last number given to a key whose name was taken.
		std::map<std::string, int> numbers = {};
	};

	bool isSound = true;
	std::string_view rest;

	documentReader(std::string_view format, std::string_view text) : rest(text), format(format) {}

	Json broken();
	std::string_view take(std::uint64_t length);
	// Has the members of a list or a map read next; it answers as takeValue() does.
	std::optional<Json> opened(container next);

	// The value that starts here; nothing when a list or a map opens, as its members are to be read first.
	virtual std::optional<Json> takeValue() = 0;
	// Takes the mark that ends a list or a map if it comes next, and says whether it did.
	virtual bool takeEndMark() { return false; }
	virtual std::string nameOf(const Json& key) const;
	// What tells the key from another one of the same name; '' when only a number can.
	virtual std::string ownerOf(const Json& key) const;
	// What a list or a map stands for once its members are read.
	virtual Json closed(Json value) { return value; }

private:
	std::string_view format;
	std::vector<container> open;
	// How many keys the value read next is in, as a map can be a key of another.
	int keysAround = 0;

	void addMember(Json member);
	// The name of a key of the innermost map, told apart from those there: 1 and "1" are two keys, and one in JSON.
	std::string freeNameOf(const Json& key);
	// The next key or value of the innermost list or map, as takeValue() gives it, or that one itself where it ends.
	std::optional<Json> nextNode();
	void enterKey();
};
