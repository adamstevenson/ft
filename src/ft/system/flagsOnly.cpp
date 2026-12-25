#include "flagsOnly.h"

#include "fail.h"

flagValues flagsOnly::of(const ftCommand& command, const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(command.spec(), arguments);
	if(parsed.positional.empty()) return parsed.flags;
	const std::string usage = text::split("\n", command.helpText(), 2)[0];
	fail(usage + ": it takes flags only, not '" + parsed.positional[0] + "'");
}
