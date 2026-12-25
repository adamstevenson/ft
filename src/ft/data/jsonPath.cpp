#include "jsonPath.h"

#include "fail.h"
#include "jsonShape.h"
#include "regex.h"
#include "wording.h"

#include <algorithm>

namespace {
	const std::string STEP = "~\\G(?:\\.\\.(?<descend>[^.\\[\\]\"]+)|\\.?(?<key>[^.\\[\\]\"]+)"
		"|\\[(?<index>\\*|-?\\d+)\\]|\\[(?<quoted>\"(?:[^\"\\\\]|\\\\.)*\")\\])~";
	// The numbers of STEP's groups.
	enum stepGroup { WHOLE, DESCENDANT, KEY, INDEX, QUOTED };
	// The document itself, at the start of a path: $.a, $[0]. In $ref the sign is a part of the key.
	const std::string ROOT = "~^\\$(?=[.\\[]|$)~";
	// A key named $ is none, since at the start of a path it is read as ROOT.
	const std::string PLAIN_KEY = "~^(?!\\$$)[A-Za-z_$][\\w$-]*$~";
	constexpr std::size_t WIDTH_SHOWN = 400;

	// A key between quotes as keyPath() writes it; one that is no JSON text as it stands.
	std::string unquoted(const std::string& quoted) {
		const Json::Parsed read = Json::parse(quoted);
		if(read.isValid()) return read.value.text();
		return quoted.substr(1, quoted.size() - 2);
	}

	jsonPath::step stepOf(const regex::match& match) {
		if(match.has(DESCENDANT)) return {jsonPath::kind::DESCEND, match[DESCENDANT]};
		if(match.has(QUOTED)) return {jsonPath::kind::KEY, unquoted(match[QUOTED])};
		if(match[INDEX] == "*" || match[KEY] == "*") return {jsonPath::kind::ALL, ""};
		if(match.has(INDEX)) return {jsonPath::kind::INDEX, "", text::toInteger(match[INDEX])};
		return {jsonPath::kind::KEY, match[KEY]};
	}

	std::string itemPath(std::string path, std::size_t index) {
		jsonPath::addIndex(path, index);
		return path;
	}

	// What one step reaches, held to MOST_PATH_BYTES.
	class reachedValues {
	public:
		jsonPath::Found found;

		void add(const std::string& path, jsonValue value) {
			pathBytes += path.size();
			if(pathBytes > jsonPath::MOST_PATH_BYTES) {
				fail("the paths of the values it reaches take over " + std::to_string(jsonPath::MOST_PATH_BYTES >> 20)
					+ " MB, as they lie so deep; give a path that reaches fewer");
			}
			found[path] = value;
		}

	private:
		std::size_t pathBytes = 0;
	};

	bool isBelow(std::string_view path, std::string_view above) {
		if(!path.starts_with(above) || path.size() == above.size()) return false;
		return path[above.size()] == '.' || path[above.size()] == '[';
	}

	std::string named(const std::string& path) {
		if(path.empty()) return "the document";
		return path;
	}

	// "services[0].port is a number".
	std::string typed(const std::string& path, jsonValue value) {
		const std::string type(jsonShape::type(value));
		if(type == "null") return named(path) + " is null";
		std::string article = "a";
		if(type == "object" || type == "array") article = "an";
		return named(path) + " is " + article + " " + type;
	}

	// A value on the way down a document, and how many of its items or fields have been gone through.
	struct openValue {
		std::size_t pathLength;
		std::vector<jsonValue> items;
		std::vector<std::pair<std::string_view, jsonValue>> fields;
		std::size_t passed = 0;

		openValue(std::size_t pathLength, jsonValue value)
			: pathLength(pathLength), items(value.items()), fields(value.fields()) {}
		bool isDone() const { return passed == items.size() + fields.size(); }
	};

	// Every value under a key of this name, at any depth below the value, in document order.
	void collectNamed(const std::string& start, jsonValue value, const std::string& key, reachedValues& reached) {
		// Of the value gone to last.
		std::string path = start;
		std::vector<openValue> open;
		open.emplace_back(path.size(), value);
		while(!open.empty()) {
			openValue& innermost = open.back();
			if(innermost.isDone()) {
				open.pop_back();
				continue;
			}
			const std::size_t index = innermost.passed++;
			path.resize(innermost.pathLength);
			if(innermost.fields.empty()) {
				const jsonValue item = innermost.items[index];
				jsonPath::addIndex(path, index);
				if(item.size() > 0) open.emplace_back(path.size(), item);
				continue;
			}
			const auto [name, item] = innermost.fields[index];
			jsonPath::addKey(path, name);
			if(name == key) reached.add(path, item);
			if(item.size() > 0) open.emplace_back(path.size(), item);
		}
	}

	// Each of these adds what one step reaches from a value, and answers why it reached nothing, or ''.
	std::string followAll(const std::string& path, jsonValue value, reachedValues& reached) {
		if(!value.isList() && !value.isObject()) return typed(path, value) + "; [*] needs an array or object";
		std::size_t index = 0;
		for(const jsonValue item : value.items()) {
			reached.add(itemPath(path, index), item);
			index++;
		}
		for(const auto& [key, item] : value.fields()) reached.add(jsonPath::keyPath(path, key), item);
		return "";
	}

	std::string followKey(const std::string& path, jsonValue value, const std::string& key, reachedValues& reached) {
		if(value.isList()) {
			return typed(path, value) + ", not an object; use " + path + "[*]." + key + " or " + path + "[0]." + key;
		}
		if(!value.isObject()) return typed(path, value) + ", not an object";
		const jsonValue item = value.find(key);
		if(!item.exists()) {
			Strings keys;
			for(const auto& [name, field] : value.fields()) keys.emplace_back(name);
			return "no key \"" + key + "\" in " + named(path) + "; its keys: " + briefList::of(keys);
		}
		reached.add(jsonPath::keyPath(path, key), item);
		return "";
	}

	std::string followIndex(const std::string& path, jsonValue value, long long index, reachedValues& reached) {
		if(!value.isList()) return typed(path, value) + ", not an array";
		const long long count = static_cast<long long>(value.size());
		if(index < 0) index += count;
		if(index < 0 || index >= count) {
			std::string range;
			if(count > 0) range = " (0 to " + std::to_string(count - 1) + ")";
			return named(path) + " has " + quantity::of(count, "item", "items") + range;
		}
		const std::size_t position = static_cast<std::size_t>(index);
		reached.add(itemPath(path, position), value.at(position));
		return "";
	}

	std::string followDescendants(const std::string& path, jsonValue value, const std::string& key,
		reachedValues& reached) {
		const std::size_t before = reached.found.size();
		collectNamed(path, value, key, reached);
		if(reached.found.size() > before) return "";
		return "no key \"" + key + "\" at any depth under " + named(path);
	}

	std::string follow(const std::string& path, jsonValue value, const jsonPath::step& step, reachedValues& reached) {
		if(step.to == jsonPath::kind::KEY) return followKey(path, value, step.key, reached);
		if(step.to == jsonPath::kind::INDEX) return followIndex(path, value, step.index, reached);
		if(step.to == jsonPath::kind::DESCEND) return followDescendants(path, value, step.key, reached);
		return followAll(path, value, reached);
	}
}

std::vector<jsonPath::step> jsonPath::steps(const std::string& path) {
	std::vector<step> steps;
	std::size_t offset = 0;
	if(regex::matches(ROOT, path)) offset = 1;
	while(offset < path.size()) {
		const std::optional<regex::match> match = regex::first(STEP, path, offset);
		if(!match) {
			fail("cannot read the path '" + path + "' from '" + path.substr(offset) + "'; write it as a.b[3].c, a[*].b or ..b");
		}
		offset = match->end();
		steps.push_back(stepOf(*match));
	}
	if(steps.empty()) fail("the path '" + path + "' names no part; write it as a.b[3].c or a[*].b");
	return steps;
}

bool jsonPath::branches(const std::vector<step>& steps) {
	return std::any_of(steps.begin(), steps.end(),
		[](const step& step) { return step.to == kind::ALL || step.to == kind::DESCEND; });
}

jsonPath::selection jsonPath::select(jsonValue root, const std::vector<step>& steps, const std::string& start) {
	selection reached;
	reached.found[start] = root;
	for(const step& step : steps) {
		reachedValues next;
		std::string problem;
		const std::string* searched = nullptr;
		for(const auto& [path, value] : reached.found) {
			// All that a search at any depth finds below a value, it has found from the value around that one.
			if(step.to == kind::DESCEND) {
				if(searched != nullptr && isBelow(path, *searched)) continue;
				searched = &path;
			}
			const std::string stopped = follow(path, value, step, next);
			if(problem.empty()) problem = stopped;
		}
		if(next.found.empty()) return {{}, problem};
		reached.found = std::move(next.found);
	}
	return reached;
}

std::string jsonPath::keyPath(const std::string& path, std::string_view key) {
	std::string joined = path;
	addKey(joined, key);
	return joined;
}

void jsonPath::addKey(std::string& path, std::string_view key) {
	if(!regex::matches(PLAIN_KEY, key)) {
		Json::Style style;
		style.bareUnicode = true;
		path += "[" + Json(std::string(key)).encoded(style).value_or("") + "]";
		return;
	}
	if(!path.empty()) path += '.';
	path += key;
}

void jsonPath::addIndex(std::string& path, std::size_t index) {
	path += "[" + std::to_string(index) + "]";
}

std::string jsonPath::shown(const std::string& path) {
	return utf8Text::middleClipped(path, WIDTH_SHOWN);
}
