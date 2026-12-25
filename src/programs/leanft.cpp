// leanft: turns the pieces that make Claude Code work through ft on and off, and is itself the two hooks among them.
#include "checkHooks.h"
#include "confinedCheck.h"
#include "fail.h"
#include "hookProgram.h"
#include "leanftCommand.h"
#include "process.h"
#include "programVersion.h"
#include "projectCheck.h"

namespace {
	// leanft hook <name> [--sandbox] <check>
	int runHook(const Strings& arguments) {
		projectCheck::rights allowed = projectCheck::rights::ITS_OWN;
		if(arguments.size() > 2 && arguments[2] == leanHooks::SANDBOX) allowed = projectCheck::rights::CONFINED;
		std::string check = projectCheck::DEFAULT;
		const std::string& last = arguments.back();
		if(arguments.size() > 2 && !last.empty() && last != leanHooks::SANDBOX) check = last;
		for(const auto& make : {checkHooks::autoCheck, checkHooks::doneGate}) {
			const std::unique_ptr<hook> hook = make(check, allowed);
			if(arguments.size() > 1 && arguments[1] == hook->name()) return hookProgram::run(*hook);
		}
		// Not exit 2, which Claude Code takes for a refusal.
		fail("leanft: the hooks are autoCheck and doneGate, with the hook's JSON on stdin", FT_ERROR);
	}
}

int main(int count, char** values) {
	process::begin(values[0]);
	const Strings arguments(values + 1, values + count);
	return console::finish("leanft", hookProgram::finish([&] {
		if(arguments.empty()) fail(leanftCommand::usage(), FT_NO_MATCH);
		if(arguments[0] == "hook") return runHook(arguments);
		if(arguments[0] == confinedCheck::ACTION) return confinedCheck::run(arguments);
		if(arguments[0] == "--version") {
			console::out("leanft " + programVersion::text() + "\n");
			return FT_OK;
		}
		if(!text::isOneOf(arguments[0], {"help", "--help", "-h"})) return leanftCommand::run(arguments);
		console::out(leanftCommand::usage());
		return FT_OK;
	}));
}
