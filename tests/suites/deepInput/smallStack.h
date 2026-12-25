#pragma once
#include "programAnswer.h"
#include "text.h"

#include <string>

// The programs under test held to a small stack, and input of many levels to run them on.
namespace smallStack {
	constexpr long long KILOBYTES = 512;

	// A command line that leaves no core file when the program crashes.
	Strings command(const std::string& program, const Strings& arguments = {}, long long kilobytes = KILOBYTES);
	programAnswer ft(const Strings& arguments, const programOptions& options = {.processorLimit = 30});

	std::string nested(const std::string& open, const std::string& inside, const std::string& close, long long levels);
}
