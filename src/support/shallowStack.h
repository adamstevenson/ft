#pragma once
#include <array>
#include <cstddef>
#include <vector>

// A stack for walking nested data. Its first items lie in the stack itself, so data of few levels costs no allocation;
// those after them go to the heap, as many as there is memory for.
template<typename Item>
class shallowStack {
public:
	bool empty() const { return count == 0; }
	std::size_t size() const { return count; }

	// Good until the next push or pop.
	Item& top() {
		if(count > NEAR) return further.back();
		return nearest[count - 1];
	}

	void push(const Item& item) {
		if(count < NEAR) {
			nearest[count] = item;
		} else {
			further.push_back(item);
		}
		count++;
	}

	void pop() {
		if(count > NEAR) further.pop_back();
		count--;
	}

private:
	static constexpr std::size_t NEAR = 8;
	// Left as it is: only what was pushed is read.
	std::array<Item, NEAR> nearest;
	std::vector<Item> further;
	std::size_t count = 0;
};
