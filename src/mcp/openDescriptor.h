#pragma once
#include <string>
#include <unistd.h>

// An open file, closed with this object. A program started meanwhile does not inherit it.
class openDescriptor {
public:
	explicit openDescriptor(int number) : number(number) {}
	~openDescriptor() { close(); }
	openDescriptor(const openDescriptor&) = delete;
	openDescriptor& operator=(const openDescriptor&) = delete;

	int get() const { return number; }
	void close() {
		if(number >= 0) ::close(number);
		number = -1;
	}

private:
	int number;
};
