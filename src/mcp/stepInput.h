#pragma once
#include "json.h"
#include "text.h"

#include <string>

// The stdin argument of a call or a step. It is text to feed. An ft_pipe step's may instead name an output an earlier
// step saved, as "name" or {"from":"name"}, the way a model used to a shell's pipe writes it, or wrapped as a template
// placeholder: "{name}", "#{name}", "${name}", "{{name}}", "$name", "__FROM_name__", or as the step key written into
// the string, "from:name".
class stepInput {
public:
	// The text to feed, '' when the call gives none.
	static std::string textOf(const Json& arguments);
	// '' when the stdin is text or not given, else the sentence that refuses it.
	static std::string refusal(const Json& arguments);
	// Which of the saved names the stdin names, '' for none.
	static std::string savedOutputNamed(const Json& arguments, const Strings& saved);
	// The name inside a value shaped like a template placeholder, '' for any other. Such a stdin is a reference to an
	// output, never text meant for the program.
	static std::string placeholderName(const Json& value);
	// The stdin as the call wrote it, on one line.
	static std::string shown(const Json& arguments);
};
