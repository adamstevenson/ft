#include "jsonLayout.h"

#include "exactNumbers.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr std::size_t INDENT = 4;
	constexpr Json::Style COMPACT = {.bareSlashes = true, .bareUnicode = true, .keepsZeroFraction = true};

	std::string itemCount(const Json& list) {
		return "(" + quantity::of(list.size(), "item", "items") + ")";
	}

	// The least a value takes in its compact form, less what its items and members take themselves. A marked number is
	// written without its marks, which are six bytes.
	std::size_t leastBytes(const Json& value) {
		if(value.isContainer()) return std::max<std::size_t>(2, value.size() + 1);
		if(value.isText()) return std::max<std::size_t>(7, value.textView().size()) - 6;
		return 1;
	}

	// Whether the compact form is certainly longer than the room, found without writing it: a value is asked this at
	// each level it is nested in, so the answer reads no more of it than would fill the room.
	bool isLongerThan(const Json& value, std::size_t room) {
		std::size_t least = leastBytes(value);
		std::vector<const Json*> pending = {&value};
		while(!pending.empty() && least <= room) {
			const Json& next = *pending.back();
			pending.pop_back();
			if(next.isList()) {
				for(const Json& item : next.items()) {
					least += leastBytes(item);
					if(item.isContainer()) pending.push_back(&item);
				}
			}
			if(next.isObject()) {
				for(const auto& [key, member] : next.fields()) {
					least += key.size() + 3 + leastBytes(member);
					if(member.isContainer()) pending.push_back(&member);
				}
			}
		}
		return least > room;
	}

	class layoutWriter {
	public:
		explicit layoutWriter(std::size_t limit) : written(limit) {}

		clippedText layoutOf(const Json& value) {
			add(value, 0);
			while(!open.empty()) addNext();
			return written.finished();
		}

	private:
		// An object or array that is split over lines, and how many of its members are written.
		struct splitValue {
			const Json* value;
			std::size_t passed = 0;
		};

		clippedWriter written;
		std::vector<splitValue> open;

		std::size_t indentation() const { return open.size() * INDENT; }

		// The lead is the width of what precedes the value on its line, a key and colon. An array says how many items
		// it has, "[ (15 items)", so they need no counting by eye.
		void add(const Json& value, std::size_t lead) {
			if(!value.isContainer()) {
				written.add(compactOf(value));
				return;
			}
			const std::size_t before = indentation() + lead;
			if(before > jsonLayout::WIDTH || isLongerThan(value, jsonLayout::WIDTH - before)) {
				split(value);
				return;
			}
			const std::string compact = compactOf(value);
			if(before + compact.size() > jsonLayout::WIDTH) {
				split(value);
				return;
			}
			written.add(compact);
			if(value.isList() && value.size() > jsonLayout::UNCOUNTED_ITEMS) written.add(" " + itemCount(value));
		}

		static std::string compactOf(const Json& value) {
			return exactNumbers::restored(value.encoded(COMPACT).value_or(""));
		}

		void split(const Json& value) {
			if(value.isObject()) {
				written.add("{\n");
			} else {
				written.add("[ " + itemCount(value) + "\n");
			}
			open.push_back({&value});
		}

		void addNext() {
			splitValue& innermost = open.back();
			const Json& value = *innermost.value;
			if(innermost.passed == value.size()) {
				end(value);
				return;
			}
			if(innermost.passed > 0) written.add(",\n");
			written.addSpaces(indentation());
			const std::size_t index = innermost.passed++;
			if(value.isList()) {
				add(value.items()[index], 0);
				return;
			}
			const auto field = value.fields().begin() + static_cast<std::ptrdiff_t>(index);
			const auto& [key, member] = *field;
			const std::string name = Json(key).plain() + ": ";
			written.add(name);
			add(member, name.size());
		}

		void end(const Json& value) {
			open.pop_back();
			written.add("\n");
			written.addSpaces(indentation());
			if(value.isObject()) {
				written.add("}");
			} else {
				written.add("]");
			}
		}
	};
}

clippedText jsonLayout::of(const Json& value, std::size_t limit) {
	return layoutWriter(limit).layoutOf(value);
}
