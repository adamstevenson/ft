#pragma once
#include "json.h"

#include <functional>
#include <string>
#include <vector>

// Goes through the leaves of a JSON value, each a scalar or an empty list or object, in the order they stand in. It
// holds the way to a leaf in a list of its own, so a value of any depth takes no more of the stack.
class leafWalk {
public:
	// The path is written a.b[0], and '' for a value that is a leaf itself.
	using visitor = std::function<void(const std::string& path, const Json& leaf)>;

	static void over(const Json& value, const visitor& visit);

private:
	struct openContainer {
		const Json* value;
		std::size_t pathLength;
		// The place of the member visited next.
		std::size_t next = 0;
	};

	const visitor& visit;
	// Of the value reached last.
	std::string path;
	std::vector<openContainer> open;

	explicit leafWalk(const visitor& visit) : visit(visit) {}

	void reach(const Json& value);
	// Reaches the next member of the innermost container, or leaves it after its last one.
	void step();
};
