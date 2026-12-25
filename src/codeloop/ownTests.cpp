#include "ownTests.h"

#include "confinement.h"
#include "fail.h"
#include "files.h"
#include "hookProgram.h"
#include "interruption.h"
#include "jsonLine.h"
#include "process.h"
#include "projectCheck.h"
#include "spokenProcess.h"

#include <cstdlib>

namespace {
	// The work of the copy: one line of JSON with what came of the tests.
	int tellOutcome(const loopCall& call) {
		const projectCheck::outcome result = projectCheck(call.folder, call.check).run();
		const Json told = Json::object({{"passed", result.hasPassed}, {"text", result.text}});
		console::out(jsonLine(told) + "\n");
		return FT_OK;
	}
}

ownTests::ownTests(const loopCall& call, const std::string& temporary) : call(call), temporary(temporary) {
	const projectCheck check(call.folder, call.check);
	wereThere = check.exists();
	if(call.isCheckGiven && !wereThere) {
		fail("codeloop: --check " + call.check + " is no file in " + call.folder + " and no program on PATH");
	}
	const std::string obstacle = check.obstacle();
	if(!obstacle.empty()) fail("codeloop: the tests cannot be run: " + obstacle);
	const std::string missing = check.missingProgram();
	if(!missing.empty()) fail("codeloop: --check " + call.check + ": there is no program " + missing);
}

ownTests::outcome ownTests::run() {
	const projectCheck check(call.folder, call.check);
	if(!check.exists() && !wereThere) return {state::none, ""};
	if(!check.exists()) return {state::failed, call.check + " is not there any more; the project needs it"};
	wereThere = true;
	const std::string obstacle = check.obstacle();
	if(!obstacle.empty()) return {state::failed, call.check + " was not run: " + obstacle};
	return runApart();
}

ownTests::outcome ownTests::runApart() const {
	const std::string errorsPath = temporary + "/tests.errors";
	const auto work = [&] {
		::setenv("TMPDIR", temporary.c_str(), 1);
		return hookProgram::finish([&] { return confinement::run(call, [&] { return tellOutcome(call); }); });
	};
	spokenProcess tests(work, errorsPath);
	if(!tests.isStarted()) return {state::failed, call.check + " could not be run: " + files::lastProblem()};
	const Json told = Json::parse(tests.line().value_or("")).value;
	const process::ending ending = tests.end();
	if(interruption::signal() != 0) return {state::brokenOff, ""};
	if(told["passed"].truthy()) return {state::passed, told["text"].text()};
	if(told.isObject()) return {state::failed, told["text"].text()};
	return {state::failed, call.check + " could not be run: exit " + std::to_string(ending.exit) + ". "
		+ text::trim(files::read(errorsPath).value_or(""))};
}
