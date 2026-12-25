#pragma once
#include "json.h"
#include "process.h"
#include "text.h"

#include <string>

// ft as this server runs it: linked in and run in a copy of this process, so a call starts no program, or the
// program FTMCP_FT_BINARY names, so a server can serve a separate build. The table of tools is always that of the
// ft that answers the calls.
class ftProgram {
public:
	// ft's exit code, stdout and stderr for these arguments.
	static process::result run(const Strings& arguments, const std::string& input = "");

	struct answer {
		// The record ft --records prints; what the call printed when it printed no record.
		Json record;
		std::string errors;
	};
	static answer recorded(Strings arguments, const std::string& input);
	// The table ft schema prints.
	static Json tools();
};
