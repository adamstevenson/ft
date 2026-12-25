#pragma once
#include "jsonDocument.h"

#include <string>
#include <vector>

// The structure of decoded JSON as indented rows: each key with its type and a sample, arrays by length and item
// type, the objects of an array merged into one key list.
class jsonShape {
public:
	using Values = std::vector<jsonValue>;

	explicit jsonShape(long long depth) : depth(depth) {}

	// What the objects among the values hold, key by key, and what the arrays among them hold, at this level.
	void emitChildren(const Values& values, const std::string& path, long long level);
	void finish() const;

	// One headline for one or more values: their type and what sums them up.
	static std::string headline(const Values& values);
	// object, array, string, number, boolean or null.
	static std::string_view type(jsonValue value);
	// JSON as ft prints it: slashes and Unicode as they are, a byte that is not UTF-8 replaced.
	static std::string encoded(const Json& value, const Json::Style& style = Json::PLAIN);

private:
	long long depth;
	long long emitted = 0;
	bool cut = false;

	void emitKeys(const Values& objects, const std::string& path, long long level);
	void emitItems(const Values& arrays, const std::string& path, long long level);
	void emitValue(const Values& values, const std::string& path, const std::string& name,
		long long level, const std::string& note);
};
