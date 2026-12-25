#pragma once
#include "jsonDocument.h"
#include "orderedMap.h"

#include <string>
#include <vector>

// A path into a JSON document: services[3].name, services[*].enabled, a["dotted.key"], and ..photos for every photos
// key at any depth below.
class jsonPath {
public:
	enum class kind { KEY, INDEX, ALL, DESCEND };

	struct step {
		kind to;
		std::string key;
		long long index = 0;
	};

	// The most bytes that the paths of the values of one document may take together. The path of a value grows with its
	// depth, so those of 200,000 values, each within the one before, would take gigabytes.
	static constexpr std::size_t MOST_PATH_BYTES = 512UL << 20;

	// Values of the document by their paths.
	using Found = orderedMap<std::string, jsonValue>;

	struct selection {
		Found found;
		// Where the first branch stopped, when nothing was reached; else ''.
		std::string problem;
	};

	static std::vector<step> steps(const std::string& path);
	// Whether the steps may reach several values.
	static bool branches(const std::vector<step>& steps);
	// Every value the steps reach from a value; path is where that one is, and is empty for the document itself.
	static selection select(jsonValue root, const std::vector<step>& steps, const std::string& path = "");
	static std::string keyPath(const std::string& path, std::string_view key);
	static void addKey(std::string& path, std::string_view key);
	static void addIndex(std::string& path, std::size_t index);
	// As it is shown: one of a value far down without its middle.
	static std::string shown(const std::string& path);
};
