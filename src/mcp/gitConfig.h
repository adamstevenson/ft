#pragma once
#include "text.h"

#include <string>

// git config as a reading command: it answers a value and never sets one, and a credential in the answer is masked.
class gitConfig {
public:
	// '' when these options only read, else why they do not.
	static std::string refusal(const Strings& options);
	// The values of more than one line whose key says it holds a secret, longest first, out of what git config -z
	// --list printed. Without -z the further lines of one look like any other line.
	static Strings longSecrets(const std::string& listing);
	// What git printed for these options, less the long secrets, the user and password of a web address, the value of a
	// key whose name says it holds a secret, and a value that has a secret's shape.
	static std::string masked(const Strings& options, std::string output, const Strings& longSecrets);
};
