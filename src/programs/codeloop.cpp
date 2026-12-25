// codeloop: gives Claude Code a coding task without a window, with the ft tools in a sandbox for its only tools, and
// goes on until the project's tests pass.
#include "codeloopCommand.h"
#include "fail.h"
#include "hookProgram.h"
#include "process.h"
#include "programVersion.h"

int main(int count, char** values) {
	process::begin(values[0]);
	const Strings arguments(values + 1, values + count);
	return console::finish("codeloop", hookProgram::finish([&] {
		if(!arguments.empty() && arguments[0] == "hook") return codeloopCommand::runHook(arguments);
		if(loopCall::isAsking(arguments, {"--help", "-h"})) {
			console::out(loopCall::usage());
			return FT_OK;
		}
		if(loopCall::isAsking(arguments, {"--version"})) {
			console::out("codeloop " + programVersion::text() + "\n");
			return FT_OK;
		}
		return codeloopCommand::run(arguments);
	}));
}
