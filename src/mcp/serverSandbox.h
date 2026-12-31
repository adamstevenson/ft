#pragma once
#include "sandbox.h"
#include "text.h"

#include <string>

// The sandbox the command line of ft-mcp asks for:
//   ft-mcp --sandbox [<folder>] [--read <path>]... [--write <path>]... [--network]
class serverSandbox {
public:
	// Fails on an argument that means nothing, so that a typing error never leaves the server without its sandbox.
	static serverSandbox of(const Strings& arguments);

	bool isAsked() const { return asked; }
	const sandbox::walls& walls() const { return asWalls; }
	// Those that can do nothing inside, without their ft_.
	Strings uselessTools() const;
	// What the model has to know of it, before the other instructions. Asked for inside the sandbox, where the
	// temporary folder is the one made for it.
	std::string instructions() const;

private:
	bool asked = false;
	sandbox::walls asWalls;
};
