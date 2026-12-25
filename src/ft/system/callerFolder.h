#pragma once
#include <string>

// The folder a call works in when it names none: the caller's base under ftmcp, else the current one.
class callerFolder {
public:
	static std::string path();
};
