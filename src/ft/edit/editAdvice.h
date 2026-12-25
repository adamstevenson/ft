#pragma once
#include "text.h"

#include <string>

// What the refusal of an edit advises, in the words of the command line, and the same for a caller of ft_batch, who
// gives a parameter where the command line has a flag or a mark.
namespace editAdvice {
	struct advice {
		const char* onCommandLine;
		const char* asParameter;
	};

	inline constexpr advice WRITE_ANYWAY = {"pass --allow-invalid to write it anyway",
		"pass allow_invalid=true to write it anyway"};
	inline constexpr advice WRITE_UNCHECKED = {"pass --allow-invalid to write it unchecked",
		"pass allow_invalid=true to write it unchecked"};
	inline constexpr advice PIN_ONE_SITE = {"pin it with a @<line> hint", "pin it with hint=<its line number>"};
	inline constexpr advice PIN_THE_SITE = {"pin the site with @NN after the command",
		"pin the site with hint=<its line number>"};

	// A refusal with each piece of advice as the caller of ft_batch gives it.
	inline std::string asParameters(std::string refusal) {
		for(const advice& each : {WRITE_ANYWAY, WRITE_UNCHECKED, PIN_ONE_SITE, PIN_THE_SITE}) {
			refusal = text::replace(each.onCommandLine, each.asParameter, refusal);
		}
		return refusal;
	}
}
