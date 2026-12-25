// ft-hook: the Claude Code hooks that steer a session to ft and hold code for a review, and the command that puts them
// into Claude Code's settings.
#include "fail.h"
#include "hookProgram.h"
#include "hooksCommand.h"
#include "process.h"
#include "programVersion.h"

namespace {
	int answer(const std::string& words) {
		console::out(words);
		return console::finish("ft-hook", FT_OK);
	}

	// A name that is no hook must not hold a session: Claude Code takes exit 2 for a refusal.
	int refuseName() {
		Strings names;
		for(const std::unique_ptr<hook>& hook : hookKinds::all()) names.push_back(hook->name());
		console::err("usage: ft-hook <" + text::join("|", names) + ">, with the hook's JSON on stdin; ft-hook help says how "
			"to turn them on and off\n");
		return FT_ERROR;
	}
}

int main(int count, char** values) {
	process::begin(values[0]);
	const Strings arguments(values + 1, values + count);
	if(arguments == Strings{"--version"}) return answer("ft-hook " + programVersion::text() + "\n");
	if(arguments.size() == 1 && text::isOneOf(arguments[0], {"help", "--help", "-h"})) {
		return answer(hooksCommand::usage());
	}
	if(hooksCommand::isAsked(arguments)) {
		return console::finish("ft-hook", hookProgram::finish([&] { return hooksCommand::run(arguments); }));
	}
	for(const std::unique_ptr<hook>& hook : hookKinds::all()) {
		if(arguments == Strings{hook->name()}) return hookProgram::run(*hook);
	}
	return refuseName();
}
