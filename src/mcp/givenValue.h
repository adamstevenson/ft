#pragma once
#include "json.h"
#include "text.h"

#include <string>

// Arguments as a model writes them: one value where a list is meant, a number where a text is.
namespace givenValue {
	// A list or an object.
	bool isGroup(const Json& value);
	// "content must be text, not true", for a boolean where a text belongs: read as 1 or '' it would be written, run or
	// matched as something nobody gave.
	std::string booleanRefusal(const std::string& name, const Json& value);
	// A field's text, '' for one not given; a number with all its digits. A list, object or boolean there is refused.
	std::string text(const Json& arguments, const std::string& name);
	// The folder a call names as its base, less a trailing slash; '' for none.
	std::string base(const Json& arguments);
	// The values of a list or object; any other value but null is a list of itself.
	Json::List list(const Json& value);
	// The texts of a field that lists them or is one. A list, object or boolean among them is refused.
	Strings texts(const Json& arguments, const std::string& name);
	// The same of a value that is only looked at: whatever is no text in it reads as ''.
	Strings texts(const Json& value);
	// A field's number, or the fallback for one not given.
	long long integer(const Json& arguments, const std::string& name, long long fallback);
	double real(const Json& arguments, const std::string& name, double fallback);
	// Gives the step the call's base, unless it names its own; a relative one of its own is under the call's.
	void lendBase(Json& step, const Json& arguments);

	// Each text once, in the order first given.
	Strings distinct(const Strings& texts);
	void append(Strings& texts, const Strings& added);
	// A program's argument ends at its first null byte, so one that holds any would name another file than the one given.
	void refuseNullBytes(const Strings& command);
	// The names of an object's fields.
	Strings keys(const Json& object);
}
