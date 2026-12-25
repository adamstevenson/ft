#pragma once
#include <unistd.h>
#include <utility>

// A socket that closes with its owner.
class openSocket {
public:
	openSocket() = default;
	explicit openSocket(int descriptor) : held(descriptor) {}
	openSocket(openSocket&& other) noexcept : held(std::exchange(other.held, -1)) {}

	openSocket& operator=(openSocket&& other) noexcept {
		std::swap(held, other.held);
		return *this;
	}

	~openSocket() {
		if(isOpen()) ::close(held);
	}

	bool isOpen() const { return held >= 0; }
	int descriptor() const { return held; }

private:
	int held = -1;
};
