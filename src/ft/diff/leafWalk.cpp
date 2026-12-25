#include "leafWalk.h"

#include "jsonPath.h"

void leafWalk::over(const Json& value, const visitor& visit) {
	leafWalk walk(visit);
	walk.reach(value);
	while(!walk.open.empty()) walk.step();
}

void leafWalk::reach(const Json& value) {
	if(value.size() == 0) {
		visit(path, value);
		return;
	}
	open.push_back({&value, path.size()});
}

void leafWalk::step() {
	openContainer& innermost = open.back();
	const Json& container = *innermost.value;
	if(innermost.next == container.size()) {
		open.pop_back();
		return;
	}
	const std::size_t index = innermost.next++;
	path.resize(innermost.pathLength);
	if(container.isList()) {
		jsonPath::addIndex(path, index);
		reach(container.items()[index]);
		return;
	}
	const auto field = container.fields().begin() + static_cast<std::ptrdiff_t>(index);
	const auto& [key, member] = *field;
	jsonPath::addKey(path, key);
	reach(member);
}
