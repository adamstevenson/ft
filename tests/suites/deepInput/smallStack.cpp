#include "smallStack.h"

Strings smallStack::command(const std::string& program, const Strings& arguments, long long kilobytes) {
	Strings held = {"/bin/sh", "-c", "ulimit -c 0; ulimit -s " + std::to_string(kilobytes) + "; exec \"$0\" \"$@\"",
		builtPrograms::path(program)};
	held.insert(held.end(), arguments.begin(), arguments.end());
	return held;
}

programAnswer smallStack::ft(const Strings& arguments, const programOptions& options) {
	return programAnswer::of(command("ft", arguments), options);
}

std::string smallStack::nested(const std::string& open, const std::string& inside, const std::string& close,
	long long levels) {
	return text::repeat(open, levels) + inside + text::repeat(close, levels);
}
