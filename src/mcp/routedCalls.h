#pragma once
#include "text.h"

#include <string>

// The ft call that does what a program ft_exec leaves to an ft tool was asked to do. Only simple arguments are read:
// one that has no sure counterpart in the tool leaves the call to the model.
class routedCalls {
public:
	// ft_grep pattern="x" files=["src"] recursive=true for grep -rn x src; '' when there is no such call.
	static std::string callFor(const std::string& program, const Strings& arguments);
};
